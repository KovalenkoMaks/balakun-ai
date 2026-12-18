#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define SPEAKER_SAMPLE_RATE_HZ 24000

// Sets up the I2S bus to the MAX98357A amplifier
esp_err_t speaker_init(void);

// Plays 16-bit mono samples and returns when they are queued. Blocks while the queue is full.
// volume_percent scales the sound: 100 plays it as is.
esp_err_t speaker_play(const int16_t *samples, size_t count, int volume_percent);
