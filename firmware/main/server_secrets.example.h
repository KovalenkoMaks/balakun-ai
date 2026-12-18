#pragma once

// Copy this file to server_secrets.h and fill it in. server_secrets.h is ignored by git.
// SERVER_HOST: the mDNS name of the machine running the server, without ".local".
//   Home Assistant answers to "homeassistant", a Mac to its name from System Settings > Sharing.
// SERVER_DEVICE_TOKEN: the same value as device_token in the Home Assistant app (or DEVICE_TOKEN in server/.env)
#define SERVER_HOST "homeassistant"
#define SERVER_PORT 8787
#define SERVER_DEVICE_TOKEN ""
