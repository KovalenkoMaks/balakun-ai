#pragma once

#include <stdbool.h>

// Starts Wi-Fi in the background and returns at once, so the toy works without it.
// Reconnects by itself when the connection is lost.
void wifi_start(void);

// True while the board is connected and has an IP address
bool wifi_is_connected(void);
