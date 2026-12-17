#pragma once

#include <stdbool.h>

// Starts Wi-Fi in the background and returns at once, so the toy works without it.
// Reconnects by itself when the connection is lost.
void wifi_start(void);

// True while the board is connected and has an IP address
bool wifi_is_connected(void);

// Wi-Fi sleeps between packets to save power, which adds delays.
// Turn the sleep off while the toy is in a conversation.
void wifi_set_low_latency(bool enabled);
