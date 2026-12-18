#pragma once

#include <stdbool.h>

// Temporary microphone check: records while the button is held, then plays the recording back

void echo_test_start(void);
void echo_test_press(void);
void echo_test_release(void);
bool echo_test_is_recording(void);
bool echo_test_is_playing(void);
