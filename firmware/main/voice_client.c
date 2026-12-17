#include "voice_client.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <string.h>

#include "cJSON.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_websocket_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "server_secrets.h"
#include "wifi.h"

#define SAMPLE_RATE_HZ 24000
#define BYTES_PER_MS (SAMPLE_RATE_HZ / 1000 * 2)
#define CHUNK_MS 40
#define CHUNK_BYTES (CHUNK_MS * BYTES_PER_MS)

#define WIFI_POLL_MS 200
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
    // Received sound minus the sound a speaker would have played by now.
    // Below zero means the speaker would have gone silent.
    int32_t min_reserve_ms;
} reply_stats_t;

// Stands in for the microphone until it arrives
extern const uint8_t test_phrase_start[] asm("_binary_test_phrase_24k_pcm_start");
extern const uint8_t test_phrase_end[] asm("_binary_test_phrase_24k_pcm_end");

static esp_websocket_client_handle_t s_client = NULL;
static QueueHandle_t s_commands = NULL;
static _Atomic voice_state_t s_state = VOICE_OFFLINE;
static _Atomic uint32_t s_released_at_ms = 0;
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

static void log_reply(void)
{
    if (s_reply.bytes == 0) {
        ESP_LOGI(TAG, "Reply ended without sound");
        return;
    }
    ESP_LOGI(TAG, "Reply ended: %" PRIu32 " ms of sound, smallest reserve %" PRId32 " ms, free RAM %" PRIu32,
             s_reply.bytes / BYTES_PER_MS, s_reply.min_reserve_ms, esp_get_free_heap_size());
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
        finish_conversation(VOICE_ERROR);
    } else if (state == VOICE_LISTENING) {
        // Leftovers of the reply that this press has interrupted
        ESP_LOGD(TAG, "Ignored %s", type);
    } else if (strcmp(type, "reply_start") == 0) {
        s_reply = (reply_stats_t){0};
        atomic_store(&s_state, VOICE_REPLYING);
    } else if (strcmp(type, "reply_end") == 0) {
        if (state == VOICE_WAITING) {
            s_reply = (reply_stats_t){0};
        }
        log_reply();
        finish_conversation(VOICE_IDLE);
    }
    cJSON_Delete(message);
}

static void handle_audio(int length)
{
    if (atomic_load(&s_state) != VOICE_REPLYING) {
        return;
    }

    const uint32_t now = now_ms();
    if (s_reply.bytes == 0) {
        s_reply.started_at_ms = now;
        s_reply.min_reserve_ms = INT32_MAX;
        ESP_LOGI(TAG, "First sound %" PRIu32 " ms after release", now - atomic_load(&s_released_at_ms));
    } else {
        const int32_t received_ms = (int32_t)(s_reply.bytes / BYTES_PER_MS);
        const int32_t reserve_ms = received_ms - (int32_t)(now - s_reply.started_at_ms);
        if (reserve_ms < s_reply.min_reserve_ms) {
            s_reply.min_reserve_ms = reserve_ms;
        }
    }
    s_reply.bytes += (uint32_t)length;
}

static void on_websocket_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    const esp_websocket_event_data_t *event = data;

    switch (id) {
    case WEBSOCKET_EVENT_DISCONNECTED:
    case WEBSOCKET_EVENT_CLOSED:
        if (atomic_load(&s_state) != VOICE_OFFLINE) {
            ESP_LOGW(TAG, "Server connection lost");
            finish_conversation(VOICE_OFFLINE);
        }
        break;
    case WEBSOCKET_EVENT_DATA:
        if (event->op_code == WS_TRANSPORT_OPCODES_BINARY) {
            handle_audio(event->data_len);
        } else if (event->op_code == WS_TRANSPORT_OPCODES_TEXT && event->data_len == event->payload_len) {
            handle_message(event->data_ptr, event->data_len);
        }
        break;
    default:
        break;
    }
}

static bool send_text(const char *text)
{
    return esp_websocket_client_send_text(s_client, text, strlen(text), pdMS_TO_TICKS(SEND_TIMEOUT_MS)) >= 0;
}

static bool send_next_chunk(size_t *position)
{
    // Silence follows when the button is held longer than the phrase
    static const uint8_t SILENCE[CHUNK_BYTES] = {0};
    const size_t left = (size_t)(test_phrase_end - test_phrase_start) - *position;
    const uint8_t *chunk = SILENCE;
    size_t size = CHUNK_BYTES;

    if (left > 0) {
        chunk = test_phrase_start + *position;
        size = left < CHUNK_BYTES ? left : CHUNK_BYTES;
        *position += size;
    }
    return esp_websocket_client_send_bin(s_client, (const char *)chunk, size, pdMS_TO_TICKS(SEND_TIMEOUT_MS)) >= 0;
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

    atomic_store(&s_state, VOICE_LISTENING);
    wifi_set_low_latency(true);

    bool sent = send_text("{\"type\":\"start\",\"sampleRate\":24000}");
    size_t position = 0;
    TickType_t wake_at = xTaskGetTickCount();
    while (sent && !is_released()) {
        sent = send_next_chunk(&position);
        vTaskDelayUntil(&wake_at, pdMS_TO_TICKS(CHUNK_MS));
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

static void voice_task(void *arg)
{
    while (!wifi_is_connected()) {
        vTaskDelay(pdMS_TO_TICKS(WIFI_POLL_MS));
    }

    esp_err_t err = esp_websocket_client_start(s_client);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Client failed to start: %s", esp_err_to_name(err));
    }

    while (true) {
        command_t command;
        if (xQueueReceive(s_commands, &command, portMAX_DELAY) == pdTRUE && command == COMMAND_PRESS) {
            send_phrase();
        }
    }
}

void voice_client_start(void)
{
    if (strlen(SERVER_URI) == 0) {
        ESP_LOGW(TAG, "No server set: fill in main/server_secrets.h");
        return;
    }

    const esp_websocket_client_config_t config = {
        .uri = SERVER_URI,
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
    ESP_ERROR_CHECK(s_commands == NULL ? ESP_ERR_NO_MEM : ESP_OK);
    const BaseType_t created = xTaskCreate(voice_task, "voice", TASK_STACK_BYTES, NULL, TASK_PRIORITY, NULL);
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
