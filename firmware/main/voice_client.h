#pragma once

typedef enum {
    VOICE_OFFLINE,   // No connection to the server
    VOICE_IDLE,      // Connected, waiting for the button
    VOICE_LISTENING, // The button is held, sound goes to the server
    VOICE_WAITING,   // The phrase is sent, the AI is thinking
    VOICE_REPLYING,  // The reply is arriving
    VOICE_ERROR,     // The last conversation failed
} voice_state_t;

// Connects to the voice server in the background and reconnects by itself.
// Call after wifi_start().
void voice_client_start(void);

// Both return at once and are safe to call while offline
void voice_client_press(void);
void voice_client_release(void);

voice_state_t voice_client_state(void);
