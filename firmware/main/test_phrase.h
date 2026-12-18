#pragma once

#include <stdint.h>

// A recorded question: 24 kHz, 16-bit, mono. Stands in for the microphone in tests.
extern const uint8_t test_phrase_start[] asm("_binary_test_phrase_24k_pcm_start");
extern const uint8_t test_phrase_end[] asm("_binary_test_phrase_24k_pcm_end");
