#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

// The microphone and the speaker share one I2S bus, so both run at this rate
#define AUDIO_SAMPLE_RATE_HZ 24000

// Sets up the I2S bus to the MAX98357A amplifier and the INMP441 microphone
esp_err_t audio_init(void);

// Plays 16-bit mono samples and returns when they are queued. Blocks while the queue is full.
// volume_percent scales the sound: 100 plays it as is.
esp_err_t audio_play(const int16_t *samples, size_t count, int volume_percent);

// Waits for up to max_count 16-bit mono samples from the microphone. Sets *read_count.
esp_err_t audio_record(int16_t *samples, size_t max_count, size_t *read_count);
