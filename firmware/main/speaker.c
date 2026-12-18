#include "speaker.h"

#include "board.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"

// Samples scaled in one pass, 10 ms of sound
#define CHUNK_SAMPLES 240
#define WRITE_TIMEOUT_MS 1000

static const char *TAG = "speaker";

static i2s_chan_handle_t s_channel = NULL;

esp_err_t speaker_init(void)
{
    i2s_chan_config_t channel_config = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    // Sends silence when there is nothing to play, instead of repeating the last sound
    channel_config.auto_clear = true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&channel_config, &s_channel, NULL), TAG, "channel");

    i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SPEAKER_SAMPLE_RATE_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = BOARD_I2S_BCLK_GPIO,
            .ws = BOARD_I2S_WS_GPIO,
            .dout = BOARD_I2S_SPEAKER_GPIO,
            .din = I2S_GPIO_UNUSED,
        },
    };
    // The amplifier plays the average of both slots, so the sound goes to both
    config.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;

    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_channel, &config), TAG, "init");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_channel), TAG, "enable");
    return ESP_OK;
}

esp_err_t speaker_play(const int16_t *samples, size_t count, int volume_percent)
{
    if (s_channel == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int16_t chunk[CHUNK_SAMPLES];
    while (count > 0) {
        const size_t size = count < CHUNK_SAMPLES ? count : CHUNK_SAMPLES;
        for (size_t i = 0; i < size; i++) {
            chunk[i] = (int16_t)(samples[i] * volume_percent / 100);
        }

        size_t written = 0;
        const esp_err_t err = i2s_channel_write(s_channel, chunk, size * sizeof(int16_t), &written,
                                                pdMS_TO_TICKS(WRITE_TIMEOUT_MS));
        if (err != ESP_OK) {
            return err;
        }
        samples += size;
        count -= size;
    }
    return ESP_OK;
}
