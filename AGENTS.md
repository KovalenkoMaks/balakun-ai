# balakun-ai

A broken Hatchimals Alive toy rebuilt on an ESP32-C6. It reacts to touch, motion and buttons, and talks with a child in Ukrainian through AI (push-to-talk on the heart button).

The plan and current progress are in `docs/ROADMAP.md`. Read it before starting a task.

## Working with the owner

- The owner is a fullstack developer (TypeScript/Go) and new to embedded and C. Explain briefly and in plain words; explain an embedded term the first time it appears.
- Work in small steps and check the result of each one before the next.
- Add one hardware module at a time: test it alone, then combine it with the rest.
- Follow the roadmap order. Do not start a later stage or settle an item from its open decisions table without asking.
- Tick a roadmap item only after it was checked on real hardware, or confirmed by the owner.

## Languages

- Nothing in Russian goes into this repository: no files, commit messages, branch names or PR text.
- Docs are in Ukrainian. Code, comments, log messages, commits and this file are in English.

## Architecture

- `firmware/` is the ESP-IDF project, `server/` is the voice proxy in TypeScript.
- The messages between them are described in `docs/PROTOCOL.md`. Change the doc, the server and the firmware together.
- Voice path: ESP32 <-> our proxy server on the Home Assistant machine <-> voice AI API. The ESP32 never calls the AI API directly.
- Heavy work (AI, memory, prompts) belongs on the server: the C6 has about 450 KB of free RAM and no PSRAM.
- Without Wi-Fi the toy must still react and play; only AI may be unavailable.

## Firmware

- ESP-IDF v5.5.7, target `esp32c6`, installed through EIM. Run from `firmware/`:
  - Build: `eim run "idf.py build" v5.5.7`
  - Flash: `eim run "idf.py -p PORT flash" v5.5.7` (find the port with `ls /dev/cu.usbmodem*`)
- `idf.py monitor` needs an interactive terminal. Agents should read the port with a short, time-limited pyserial script instead.
- If the log says `waiting for download`, the app is not running: ask the owner to press RESET.
- Change settings in `sdkconfig.defaults`, never in the generated `sdkconfig`. Existing values in `sdkconfig` win, so delete that file and rebuild to apply new defaults.
- Add libraries through `idf_component.yml` and commit `dependencies.lock`.
- Check current ESP-IDF docs for v5.5 before using an API; do not rely on memory.
- A firmware change is done when it builds without warnings. Say clearly if it was not tested on the board.

## Server

- Node 24 runs the TypeScript files directly, there is no build step. Run from `server/`:
  - Start: `npm start`
  - Check: `npm run typecheck && npm test`
  - Talk without the board: `npm run talk -- phrase.wav reply.wav` (mono 16-bit WAV, 16 or 24 kHz)
- On the Raspberry Pi the server runs as a Home Assistant app: `config.yaml` and `Dockerfile` in `server/`, steps in `docs/HOME_ASSISTANT.md`. Keep the version in both files equal.
- `VOICE_PROVIDER=echo` sends the user's voice back and needs no key. Use it to test the audio path.
- Everything specific to one AI stays in its `*-provider.ts` file, so the AI can be replaced without touching the firmware.
- Settings and keys are in `server/.env`. Never print its values.

## C code

- Always use braces, even for a one-line `if`.
- Check every `esp_err_t`. `ESP_ERROR_CHECK` is for startup only; at runtime handle the error so one failed module does not reboot the toy.
- Do not block in interrupts or callbacks; pass work to a task through a queue.
- Name constants with units, for example `BLINK_PERIOD_MS`. Keep pin numbers in one place.

## Hardware

- Boards: ESP32-C6-DevKitC-1 on the breadboard, XIAO ESP32-C6 (11 GPIO, 4 MB flash) inside the toy later. Pin choices must be portable to the XIAO.
- Take care with GPIO 4, 5, 8, 9 and 15 (they affect boot) and 12 and 13 (USB).
- GPIO pins are 3.3 V only. Never connect 5 V to them.
- The microphone and the amplifier share one I2S: common BCLK and WS, separate data lines.
- Never power the motor from a GPIO or the board's 3.3 V pin: it runs from the batteries through the DRV8833, with a common ground.
- Before any wiring, give a pin-to-pin table and remind the owner to unplug USB and batteries.
- Never guess a pinout or a voltage: check the datasheet or ask for a photo of the module.

## Safety and privacy

- This is a toy for a child. Flag anything that may overheat, short-circuit, pinch or come loose.
- The motor needs a time limit in code, so it stops even if the limit switch fails.
- Never commit API keys, Wi-Fi passwords, the child's name or age, recordings or conversation logs.
- The AI API key is stored only on the server, never in the firmware.

## Git

- Commit or push only when the owner asks.
- `origin` uses the `github-personal` SSH alias, and commits use the personal email set in this repository. Do not change either.
