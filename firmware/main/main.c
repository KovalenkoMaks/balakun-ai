#include <inttypes.h>
#include <stdbool.h>

#include "board.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "wifi.h"

#define BUTTON_POLL_MS 10
// Contacts bounce for a few ms, so a new state counts only after it holds this long
#define BUTTON_DEBOUNCE_MS 30

static const char *TAG = "balakun";

typedef struct {
    const char *name;
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} color_t;

// Values are 0-255; 16 is already bright enough up close
static const color_t COLORS[] = {
    {"red", 16, 0, 0},
    {"green", 0, 16, 0},
    {"blue", 0, 0, 16},
};
static const size_t COLOR_COUNT = sizeof(COLORS) / sizeof(COLORS[0]);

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

static void show_color(led_strip_handle_t led, const color_t *color)
{
    esp_err_t err = led_strip_set_pixel(led, 0, color->red, color->green, color->blue);
    if (err == ESP_OK) {
        err = led_strip_refresh(led);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "LED update failed: %s", esp_err_to_name(err));
    }
}

static void turn_off(led_strip_handle_t led)
{
    esp_err_t err = led_strip_clear(led);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "LED clear failed: %s", esp_err_to_name(err));
    }
}

// Entry point of the firmware, like main() in a regular program
void app_main(void)
{
    led_strip_handle_t led = create_led();
    init_button();
    wifi_start();
    ESP_LOGI(TAG, "Ready: hold the BOOT button");

    bool pressed = false;
    int changing_for_ms = 0;
    int64_t pressed_at_us = 0;
    size_t color_index = 0;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(BUTTON_POLL_MS));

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
            const color_t *color = &COLORS[color_index];
            color_index = (color_index + 1) % COLOR_COUNT;
            pressed_at_us = esp_timer_get_time();
            show_color(led, color);
            ESP_LOGI(TAG, "Button pressed, LED: %s", color->name);
        } else {
            const int64_t held_ms = (esp_timer_get_time() - pressed_at_us) / 1000;
            turn_off(led);
            ESP_LOGI(TAG, "Button released after %" PRId64 " ms", held_ms);
        }
    }
}
