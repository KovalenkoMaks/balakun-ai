#include <inttypes.h>
#include <stdbool.h>
#include <string.h>

#include "board.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "speaker.h"
#include "test_phrase.h"
#include "voice_client.h"
#include "wifi.h"

#define BUTTON_POLL_MS 10
// Contacts bounce for a few ms, so a new state counts only after it holds this long
#define BUTTON_DEBOUNCE_MS 30
// The speaker's power rating is unknown: start quiet and raise step by step
#define SPEAKER_VOLUME_PERCENT 100

static const char *TAG = "balakun";

typedef struct {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} color_t;

// Values are 0-255; 16 is already bright enough up close
static const color_t COLOR_OFF = {0, 0, 0};
static const color_t COLOR_RED = {16, 0, 0};
static const color_t COLOR_GREEN = {0, 16, 0};
static const color_t COLOR_BLUE = {0, 0, 16};
static const color_t COLOR_YELLOW = {12, 8, 0};

static led_strip_handle_t create_led(void)
{
    led_strip_handle_t led = NULL;
    const led_strip_config_t strip_config = {
        .strip_gpio_num = BOARD_LED_GPIO,
        .max_leds = 1,
    };
    const led_strip_rmt_config_t rmt_config = {
        .resolution_hz = 10 * 1000 * 1000,
    };

    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_config, &rmt_config, &led));
    ESP_ERROR_CHECK(led_strip_clear(led));
    return led;
}

static void init_button(void)
{
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << BOARD_BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        // Keeps the pin at 1 until the button connects it to ground
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&config));
}

static bool is_button_down(void)
{
    return gpio_get_level(BOARD_BUTTON_GPIO) == 0;
}

static void show_color(led_strip_handle_t led, color_t color)
{
    esp_err_t err = led_strip_set_pixel(led, 0, color.red, color.green, color.blue);
    if (err == ESP_OK) {
        err = led_strip_refresh(led);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "LED update failed: %s", esp_err_to_name(err));
    }
}

static color_t choose_color(voice_state_t state, bool pressed)
{
    switch (state) {
    case VOICE_OFFLINE:
        return pressed ? COLOR_RED : COLOR_OFF;
    case VOICE_LISTENING:
        return COLOR_BLUE;
    case VOICE_WAITING:
        return COLOR_YELLOW;
    case VOICE_REPLYING:
        return COLOR_GREEN;
    case VOICE_ERROR:
        return COLOR_RED;
    case VOICE_IDLE:
    default:
        return COLOR_OFF;
    }
}

// Checks the amplifier and the speaker once at startup
static void play_test_phrase(void)
{
    esp_err_t err = speaker_init();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "Playing the test phrase at %d%% volume", SPEAKER_VOLUME_PERCENT);
        const size_t count = (size_t)(test_phrase_end - test_phrase_start) / sizeof(int16_t);
        err = speaker_play((const int16_t *)test_phrase_start, count, SPEAKER_VOLUME_PERCENT);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Speaker failed: %s", esp_err_to_name(err));
    }
}

// Entry point of the firmware, like main() in a regular program
void app_main(void)
{
    led_strip_handle_t led = create_led();
    init_button();
    play_test_phrase();
    wifi_start();
    voice_client_start();
    ESP_LOGI(TAG, "Ready: hold the BOOT button");

    bool pressed = false;
    int changing_for_ms = 0;
    int64_t pressed_at_us = 0;
    color_t shown = COLOR_OFF;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(BUTTON_POLL_MS));

        const color_t color = choose_color(voice_client_state(), pressed);
        if (memcmp(&color, &shown, sizeof(color)) != 0) {
            show_color(led, color);
            shown = color;
        }

        if (is_button_down() == pressed) {
            changing_for_ms = 0;
            continue;
        }

        changing_for_ms += BUTTON_POLL_MS;
        if (changing_for_ms < BUTTON_DEBOUNCE_MS) {
            continue;
        }

        pressed = !pressed;
        changing_for_ms = 0;

        if (pressed) {
            pressed_at_us = esp_timer_get_time();
            voice_client_press();
            ESP_LOGI(TAG, "Button pressed");
        } else {
            const int64_t held_ms = (esp_timer_get_time() - pressed_at_us) / 1000;
            voice_client_release();
            ESP_LOGI(TAG, "Button released after %" PRId64 " ms", held_ms);
        }
    }
}
