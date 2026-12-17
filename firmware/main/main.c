#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"

// Built-in WS2812 LED on the ESP32-C6-DevKitC-1
#define LED_GPIO 8
#define BLINK_PERIOD_MS 500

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
        .strip_gpio_num = LED_GPIO,
        .max_leds = 1,
    };
    const led_strip_rmt_config_t rmt_config = {
        .resolution_hz = 10 * 1000 * 1000,
    };

    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_config, &rmt_config, &led));
    return led;
}

// Entry point of the firmware, like main() in a regular program
void app_main(void)
{
    led_strip_handle_t led = create_led();

    for (size_t i = 0;; i = (i + 1) % COLOR_COUNT) {
        const color_t *color = &COLORS[i];
        ESP_LOGI(TAG, "LED: %s", color->name);

        ESP_ERROR_CHECK(led_strip_set_pixel(led, 0, color->red, color->green, color->blue));
        ESP_ERROR_CHECK(led_strip_refresh(led));
        vTaskDelay(pdMS_TO_TICKS(BLINK_PERIOD_MS));

        ESP_ERROR_CHECK(led_strip_clear(led));
        vTaskDelay(pdMS_TO_TICKS(BLINK_PERIOD_MS));
    }
}
