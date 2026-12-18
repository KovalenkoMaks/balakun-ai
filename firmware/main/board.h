#pragma once

// Pin map of the ESP32-C6-DevKitC-1 (a QSZNTEC copy, its pin order differs from the original). Keep all pin numbers in this file.

// Built-in WS2812 RGB LED
#define BOARD_LED_GPIO 8

// WS2812B LED behind the heart light guide, DIN wire. This is the TX pin (D6 on the XIAO),
// so the console runs over USB only (see sdkconfig.defaults).
#define BOARD_HEART_LED_GPIO 16

// Talk button (the paw or the heart), wired between the pin and GND: reads 0 while pressed.
// GPIO0-7 can wake the C6 from deep sleep, this is D2 on the XIAO ESP32-C6.
#define BOARD_TALK_BUTTON_GPIO 2

// Built-in BOOT button, works as a second talk button on the breadboard
#define BOARD_BOOT_BUTTON_GPIO 9

// I2S sound bus, shared by the amplifier and the microphone. Wiring: docs/WIRING.md
// The same GPIOs are D8, D9, D10 and D3 on the XIAO ESP32-C6.
#define BOARD_I2S_BCLK_GPIO 19
#define BOARD_I2S_WS_GPIO 20
#define BOARD_I2S_SPEAKER_GPIO 18
#define BOARD_I2S_MIC_GPIO 21
