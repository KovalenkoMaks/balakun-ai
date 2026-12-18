#include "audio.h"

#include "board.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"

// Samples converted in one pass, 10 ms of sound
#define CHUNK_SAMPLES 240
#define IO_TIMEOUT_MS 1000
// The microphone is quiet: speech arrives far below full scale. 4 = +12 dB, chosen by ear.
#define MIC_GAIN 4

static const char *TAG = "audio";

static i2s_chan_handle_t s_speaker = NULL;
static i2s_chan_handle_t s_mic = NULL;

esp_err_t audio_init(void)
{
    i2s_chan_config_t channel_config = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    // Sends silence when there is nothing to play, instead of repeating the last sound
    channel_config.auto_clear = true;
    // Both channels in one call share BCLK and WS: this is how one bus serves both modules
    ESP_RETURN_ON_ERROR(i2s_new_channel(&channel_config, &s_speaker, &s_mic), TAG, "channels");

    // The INMP441 sends 24-bit samples in 32-bit slots, so both directions use 32 bits
    i2s_std_config_t config = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = BOARD_I2S_BCLK_GPIO,
            .ws = BOARD_I2S_WS_GPIO,
            .dout = BOARD_I2S_SPEAKER_GPIO,
            .din = BOARD_I2S_MIC_GPIO,
        },
    };
    // The amplifier plays the average of both slots, so the sound goes to both
    config.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_speaker, &config), TAG, "speaker");
    // The microphone talks in the left slot because its L/R pin is on GND
    config.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_mic, &config), TAG, "mic");

    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_speaker), TAG, "speaker enable");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_mic), TAG, "mic enable");
    return ESP_OK;
}

static int16_t clamp_to_16_bits(int32_t value)
{
    if (value > INT16_MAX) {
        return INT16_MAX;
    }
    if (value < INT16_MIN) {
        return INT16_MIN;
    }
    return (int16_t)value;
}

esp_err_t audio_play(const int16_t *samples, size_t count, int volume_percent)
{
    if (s_speaker == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int32_t chunk[CHUNK_SAMPLES];
    while (count > 0) {
        const size_t size = count < CHUNK_SAMPLES ? count : CHUNK_SAMPLES;
        for (size_t i = 0; i < size; i++) {
            // A 16-bit sample goes into the upper half of the 32-bit slot
            chunk[i] = (int32_t)(samples[i] * volume_percent / 100) * 65536;
        }

        size_t written = 0;
        ESP_RETURN_ON_ERROR(i2s_channel_write(s_speaker, chunk, size * sizeof(int32_t), &written,
                                              pdMS_TO_TICKS(IO_TIMEOUT_MS)),
                            TAG, "write");
        samples += size;
        count -= size;
    }
    return ESP_OK;
}

esp_err_t audio_record(int16_t *samples, size_t max_count, size_t *read_count)
{
    *read_count = 0;
    if (s_mic == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int32_t chunk[CHUNK_SAMPLES];
    const size_t size = max_count < CHUNK_SAMPLES ? max_count : CHUNK_SAMPLES;
    size_t bytes = 0;
    ESP_RETURN_ON_ERROR(
        i2s_channel_read(s_mic, chunk, size * sizeof(int32_t), &bytes, pdMS_TO_TICKS(IO_TIMEOUT_MS)), TAG,
        "read");

    const size_t count = bytes / sizeof(int32_t);
    for (size_t i = 0; i < count; i++) {
        // Keep the upper 16 of the 24 meaningful bits, then make speech louder
        samples[i] = clamp_to_16_bits((chunk[i] >> 16) * MIC_GAIN);
    }
    *read_count = count;
    return ESP_OK;
}
