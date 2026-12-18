#include "echo_test.h"

#include <inttypes.h>
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>

#include "audio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MAX_RECORD_MS 3000
#define MAX_SAMPLES (AUDIO_SAMPLE_RATE_HZ / 1000 * MAX_RECORD_MS)
#define PLAY_VOLUME_PERCENT 100
#define TASK_STACK_BYTES 4096
#define TASK_PRIORITY 5

static const char *TAG = "echo";

static TaskHandle_t s_task = NULL;
static int16_t *s_recording = NULL;
static atomic_bool s_held = false;
static atomic_bool s_recording_now = false;
static atomic_bool s_playing_now = false;

static void log_level(const int16_t *samples, size_t count)
{
    int32_t peak = 0;
    for (size_t i = 0; i < count; i++) {
        const int32_t value = abs(samples[i]);
        if (value > peak) {
            peak = value;
        }
    }
    const double peak_dbfs = peak > 0 ? 20.0 * log10(peak / 32768.0) : -96.0;
    ESP_LOGI(TAG, "Recorded %" PRIu32 " ms, loudest point %.0f dBFS (0 is the limit)",
             (uint32_t)(count * 1000 / AUDIO_SAMPLE_RATE_HZ), peak_dbfs);
}

static void echo_task(void *arg)
{
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        atomic_store(&s_recording_now, true);
        size_t count = 0;
        while (atomic_load(&s_held) && count < MAX_SAMPLES) {
            size_t read = 0;
            if (audio_record(s_recording + count, MAX_SAMPLES - count, &read) != ESP_OK) {
                break;
            }
            count += read;
        }
        atomic_store(&s_recording_now, false);
        log_level(s_recording, count);

        atomic_store(&s_playing_now, true);
        const esp_err_t err = audio_play(s_recording, count, PLAY_VOLUME_PERCENT);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Playback failed: %s", esp_err_to_name(err));
        }
        // audio_play returns when the sound is queued; let the queue play out
        vTaskDelay(pdMS_TO_TICKS(100));
        atomic_store(&s_playing_now, false);
    }
}

void echo_test_start(void)
{
    esp_err_t err = audio_init();
    if (err == ESP_OK) {
        s_recording = malloc(MAX_SAMPLES * sizeof(int16_t));
        err = s_recording != NULL ? ESP_OK : ESP_ERR_NO_MEM;
    }
    if (err == ESP_OK && xTaskCreate(echo_task, "echo", TASK_STACK_BYTES, NULL, TASK_PRIORITY, &s_task) != pdPASS) {
        err = ESP_ERR_NO_MEM;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Echo test unavailable: %s", esp_err_to_name(err));
        return;
    }
    ESP_LOGI(TAG, "Hold BOOT and speak for up to %d ms", MAX_RECORD_MS);
}

void echo_test_press(void)
{
    if (s_task == NULL || atomic_load(&s_playing_now)) {
        return;
    }
    atomic_store(&s_held, true);
    xTaskNotifyGive(s_task);
}

void echo_test_release(void)
{
    atomic_store(&s_held, false);
}

bool echo_test_is_recording(void)
{
    return atomic_load(&s_recording_now);
}

bool echo_test_is_playing(void)
{
    return atomic_load(&s_playing_now);
}
