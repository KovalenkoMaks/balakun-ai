#include "voice_client.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "cJSON.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_websocket_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "mdns.h"
#include "server_secrets.h"
#include "wifi.h"

#define BYTES_PER_MS (AUDIO_SAMPLE_RATE_HZ / 1000 * 2)
#define CHUNK_MS 40
#define CHUNK_SAMPLES (CHUNK_MS * AUDIO_SAMPLE_RATE_HZ / 1000)

// Holds the reply between the network and the speaker. The server stays at most 500 ms ahead.
#define REPLY_BUFFER_MS 1000
// Wait for this much of the reply before playing, so a late packet does not cut the sound
#define PREBUFFER_MS 200
#define PLAY_VOLUME_PERCENT 100
#define PLAY_WAIT_MS 20

#define WIFI_POLL_MS 200
#define RESOLVE_TIMEOUT_MS 2000
#define RESOLVE_RETRY_MS 3000
// After this long without the server, look its address up again: it may have changed
#define RELOOKUP_AFTER_MS 15000
#define COMMAND_WAIT_MS 1000
#define URI_MAX_LENGTH 64
#define RECONNECT_DELAY_MS 3000
#define NETWORK_TIMEOUT_MS 5000
#define SEND_TIMEOUT_MS 1000

#define RX_BUFFER_BYTES 4096
#define CLIENT_STACK_BYTES 6144
#define TASK_STACK_BYTES 4096
#define TASK_PRIORITY 5
#define COMMAND_QUEUE_LENGTH 8

static const char *TAG = "voice";

typedef enum {
    COMMAND_PRESS,
    COMMAND_RELEASE,
} command_t;

// How well the reply arrives. Only the WebSocket task touches it.
typedef struct {
    uint32_t started_at_ms;
    uint32_t bytes;
    uint32_t dropped_bytes;
} reply_stats_t;

static esp_websocket_client_handle_t s_client = NULL;
static QueueHandle_t s_commands = NULL;
static StreamBufferHandle_t s_reply_audio = NULL;
static TaskHandle_t s_player = NULL;
static _Atomic voice_state_t s_state = VOICE_OFFLINE;
static _Atomic uint32_t s_released_at_ms = 0;
// The server has sent the whole reply; the speaker may still be playing it
static atomic_bool s_reply_ended = false;
// Changes when a reply starts or is interrupted, so the player drops an old one
static _Atomic uint32_t s_reply_id = 0;
static reply_stats_t s_reply;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void finish_conversation(voice_state_t state)
{
    atomic_store(&s_state, state);
    wifi_set_low_latency(false);
}

static void handle_message(const char *text, int length)
{
    cJSON *message = cJSON_ParseWithLength(text, length);
    const char *type = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(message, "type"));
    const voice_state_t state = atomic_load(&s_state);

    if (type == NULL) {
        ESP_LOGW(TAG, "Unreadable message from the server");
    } else if (strcmp(type, "ready") == 0) {
        ESP_LOGI(TAG, "Server is ready");
        atomic_store(&s_state, VOICE_IDLE);
    } else if (strcmp(type, "error") == 0) {
        const char *code = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(message, "code"));
        ESP_LOGW(TAG, "Server error: %s", code != NULL ? code : "unknown");
        atomic_fetch_add(&s_reply_id, 1);
        finish_conversation(VOICE_ERROR);
    } else if (state == VOICE_LISTENING) {
        // Leftovers of the reply that this press has interrupted
        ESP_LOGD(TAG, "Ignored %s", type);
    } else if (strcmp(type, "reply_start") == 0) {
        s_reply = (reply_stats_t){0};
        atomic_store(&s_reply_ended, false);
        atomic_fetch_add(&s_reply_id, 1);
        atomic_store(&s_state, VOICE_REPLYING);
        xTaskNotifyGive(s_player);
    } else if (strcmp(type, "reply_end") == 0) {
        if (state == VOICE_WAITING) {
            ESP_LOGI(TAG, "Reply ended without sound");
            finish_conversation(VOICE_IDLE);
        } else if (state == VOICE_REPLYING) {
            ESP_LOGI(TAG, "Reply received: %" PRIu32 " ms of sound, %" PRIu32 " ms dropped",
                     s_reply.bytes / BYTES_PER_MS, s_reply.dropped_bytes / BYTES_PER_MS);
            atomic_store(&s_reply_ended, true);
        }
    }
    cJSON_Delete(message);
}

static void handle_audio(const char *data, int length)
{
    if (atomic_load(&s_state) != VOICE_REPLYING) {
        return;
    }
    if (s_reply.bytes == 0) {
        s_reply.started_at_ms = now_ms();
        ESP_LOGI(TAG, "First sound %" PRIu32 " ms after release", s_reply.started_at_ms - atomic_load(&s_released_at_ms));
    }
    // Never waits: the WebSocket task must keep reading the network
    const size_t sent = xStreamBufferSend(s_reply_audio, data, (size_t)length, 0);
    s_reply.bytes += (uint32_t)sent;
    s_reply.dropped_bytes += (uint32_t)((size_t)length - sent);
}

static void on_websocket_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    const esp_websocket_event_data_t *event = data;

    switch (id) {
    case WEBSOCKET_EVENT_DISCONNECTED:
    case WEBSOCKET_EVENT_CLOSED:
        if (atomic_load(&s_state) != VOICE_OFFLINE) {
            ESP_LOGW(TAG, "Server connection lost");
            atomic_fetch_add(&s_reply_id, 1);
            finish_conversation(VOICE_OFFLINE);
        }
        break;
    case WEBSOCKET_EVENT_DATA:
        if (event->op_code == WS_TRANSPORT_OPCODES_BINARY) {
            handle_audio(event->data_ptr, event->data_len);
        } else if (event->op_code == WS_TRANSPORT_OPCODES_TEXT && event->data_len == event->payload_len) {
            handle_message(event->data_ptr, event->data_len);
        }
        break;
    default:
        break;
    }
}

static bool is_current_reply(uint32_t reply_id)
{
    return atomic_load(&s_reply_id) == reply_id && atomic_load(&s_state) == VOICE_REPLYING;
}

static void play_reply(uint32_t reply_id)
{
    static int16_t chunk[CHUNK_SAMPLES];
    const size_t prebuffer_bytes = PREBUFFER_MS * BYTES_PER_MS;

    while (is_current_reply(reply_id) && !atomic_load(&s_reply_ended) &&
           xStreamBufferBytesAvailable(s_reply_audio) < prebuffer_bytes) {
        vTaskDelay(pdMS_TO_TICKS(PLAY_WAIT_MS));
    }

    while (is_current_reply(reply_id)) {
        const size_t bytes = xStreamBufferReceive(s_reply_audio, chunk, sizeof(chunk), pdMS_TO_TICKS(PLAY_WAIT_MS));
        if (bytes > 0) {
            const esp_err_t err = audio_play(chunk, bytes / sizeof(int16_t), PLAY_VOLUME_PERCENT);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "Playback failed: %s", esp_err_to_name(err));
            }
        } else if (atomic_load(&s_reply_ended)) {
            ESP_LOGI(TAG, "Reply played, free RAM %" PRIu32, esp_get_free_heap_size());
            voice_state_t expected = VOICE_REPLYING;
            if (atomic_compare_exchange_strong(&s_state, &expected, VOICE_IDLE)) {
                wifi_set_low_latency(false);
            }
            return;
        }
    }
}

static void player_task(void *arg)
{
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        play_reply(atomic_load(&s_reply_id));
        // Nobody waits on the buffer now, so it can be emptied for the next reply
        xStreamBufferReset(s_reply_audio);
    }
}

static bool send_text(const char *text)
{
    return esp_websocket_client_send_text(s_client, text, strlen(text), pdMS_TO_TICKS(SEND_TIMEOUT_MS)) >= 0;
}

static bool send_mic_chunk(void)
{
    static int16_t chunk[CHUNK_SAMPLES];
    size_t count = 0;
    while (count < CHUNK_SAMPLES) {
        size_t read = 0;
        if (audio_record(chunk + count, CHUNK_SAMPLES - count, &read) != ESP_OK) {
            ESP_LOGW(TAG, "Microphone read failed");
            return false;
        }
        count += read;
    }
    return esp_websocket_client_send_bin(s_client, (const char *)chunk, sizeof(chunk), pdMS_TO_TICKS(SEND_TIMEOUT_MS)) >=
           0;
}

static bool is_released(void)
{
    command_t command;
    return xQueueReceive(s_commands, &command, 0) == pdTRUE && command == COMMAND_RELEASE;
}

// Runs from the press to the release of the button
static void send_phrase(void)
{
    if (atomic_load(&s_state) == VOICE_OFFLINE) {
        ESP_LOGW(TAG, "Not connected to the server");
        return;
    }

    // A press while the toy talks cuts the reply off
    atomic_fetch_add(&s_reply_id, 1);
    atomic_store(&s_state, VOICE_LISTENING);
    wifi_set_low_latency(true);

    // The microphone sets the pace: each chunk takes 40 ms to record
    bool sent = send_text("{\"type\":\"start\",\"sampleRate\":24000}");
    while (sent && !is_released()) {
        sent = send_mic_chunk();
    }

    if (sent) {
        atomic_store(&s_released_at_ms, now_ms());
        // Fails when an error has already ended this conversation, then the error stays
        voice_state_t expected = VOICE_LISTENING;
        atomic_compare_exchange_strong(&s_state, &expected, VOICE_WAITING);
        sent = send_text("{\"type\":\"stop\"}");
    }
    if (!sent) {
        ESP_LOGW(TAG, "Sending failed");
        finish_conversation(esp_websocket_client_is_connected(s_client) ? VOICE_ERROR : VOICE_OFFLINE);
    }
}

// Finds the server by its mDNS name, so its IP address may change
static void resolve_server(char *uri, size_t size)
{
    while (true) {
        esp_ip4_addr_t address = {0};
        const esp_err_t err = mdns_query_a(SERVER_HOST, RESOLVE_TIMEOUT_MS, &address);
        if (err == ESP_OK) {
            snprintf(uri, size, "ws://" IPSTR ":%d/toy", IP2STR(&address), SERVER_PORT);
            ESP_LOGI(TAG, "Server %s.local is at %s", SERVER_HOST, uri);
            return;
        }
        ESP_LOGW(TAG, "Server %s.local not found (%s), retry in %d ms", SERVER_HOST, esp_err_to_name(err),
                 RESOLVE_RETRY_MS);
        vTaskDelay(pdMS_TO_TICKS(RESOLVE_RETRY_MS));
    }
}

static void connect_client(const char *uri)
{
    esp_err_t err = esp_websocket_client_set_uri(s_client, uri);
    if (err == ESP_OK) {
        err = esp_websocket_client_start(s_client);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Client failed to start: %s", esp_err_to_name(err));
    }
}

static void voice_task(void *arg)
{
    static char uri[URI_MAX_LENGTH];

    while (!wifi_is_connected()) {
        vTaskDelay(pdMS_TO_TICKS(WIFI_POLL_MS));
    }
    ESP_ERROR_CHECK(mdns_init());
    resolve_server(uri, sizeof(uri));
    connect_client(uri);

    uint32_t online_at_ms = now_ms();
    while (true) {
        command_t command;
        if (xQueueReceive(s_commands, &command, pdMS_TO_TICKS(COMMAND_WAIT_MS)) == pdTRUE &&
            command == COMMAND_PRESS) {
            send_phrase();
        }

        if (atomic_load(&s_state) != VOICE_OFFLINE || !wifi_is_connected()) {
            online_at_ms = now_ms();
        } else if (now_ms() - online_at_ms >= RELOOKUP_AFTER_MS) {
            ESP_LOGW(TAG, "Server unreachable, looking it up again");
            esp_websocket_client_stop(s_client);
            resolve_server(uri, sizeof(uri));
            connect_client(uri);
            online_at_ms = now_ms();
        }
    }
}

void voice_client_start(void)
{
    if (strlen(SERVER_HOST) == 0 || strlen(SERVER_DEVICE_TOKEN) == 0) {
        ESP_LOGW(TAG, "No server set: fill in main/server_secrets.h");
        return;
    }

    esp_err_t err = audio_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Sound is unavailable: %s", esp_err_to_name(err));
        return;
    }

    const esp_websocket_client_config_t config = {
        // The real address comes from mDNS once Wi-Fi is up
        .uri = "ws://0.0.0.0/toy",
        .headers = "Authorization: Bearer " SERVER_DEVICE_TOKEN "\r\n",
        .buffer_size = RX_BUFFER_BYTES,
        .task_stack = CLIENT_STACK_BYTES,
        .task_prio = TASK_PRIORITY,
        .reconnect_timeout_ms = RECONNECT_DELAY_MS,
        .network_timeout_ms = NETWORK_TIMEOUT_MS,
        .enable_close_reconnect = true,
    };
    s_client = esp_websocket_client_init(&config);
    ESP_ERROR_CHECK(s_client == NULL ? ESP_FAIL : ESP_OK);
    ESP_ERROR_CHECK(esp_websocket_register_events(s_client, WEBSOCKET_EVENT_ANY, on_websocket_event, NULL));

    s_commands = xQueueCreate(COMMAND_QUEUE_LENGTH, sizeof(command_t));
    s_reply_audio = xStreamBufferCreate(REPLY_BUFFER_MS * BYTES_PER_MS, 1);
    ESP_ERROR_CHECK(s_commands == NULL || s_reply_audio == NULL ? ESP_ERR_NO_MEM : ESP_OK);

    BaseType_t created = xTaskCreate(player_task, "player", TASK_STACK_BYTES, NULL, TASK_PRIORITY, &s_player);
    if (created == pdPASS) {
        created = xTaskCreate(voice_task, "voice", TASK_STACK_BYTES, NULL, TASK_PRIORITY, NULL);
    }
    ESP_ERROR_CHECK(created == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}

static void send_command(command_t command)
{
    if (s_commands != NULL && xQueueSend(s_commands, &command, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Button event dropped");
    }
}

void voice_client_press(void)
{
    send_command(COMMAND_PRESS);
}

void voice_client_release(void)
{
    send_command(COMMAND_RELEASE);
}

voice_state_t voice_client_state(void)
{
    return atomic_load(&s_state);
}
