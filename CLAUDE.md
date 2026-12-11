# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

DIY ESP32-based cistern water-level monitor: the solar-powered **outdoor sensor node**. PlatformIO project targeting `esp32dev` with the Arduino framework (see [platformio.ini](platformio.ini)). The indoor CrowPanel e-paper display and admin page live in the sibling repo `../cistern-water-level-monitor-eink-display`.

- [src/main.cpp](src/main.cpp) is the field firmware:
  - It deep-sleeps and wakes on the timer, a rain-gauge tip (ext0, GPIO 27) or the BOOT button (ext1, GPIO 0).
  - It reads tank level (JSN-SR04T), battery and solar, and sends JSON to the CrowPanel over ESP-NOW.
  - It applies the CrowPanel's reply: settings (gap and interval, kept in NVS) and firmware updates.
  - The node never joins Wi-Fi.
- [lib/node_ota/](lib/node_ota/) pulls firmware from the CrowPanel over ESP-NOW in 240-byte chunks. That's needed because the router isolates the two boards' subnets.
- [bench_main.txt](bench_main.txt) is the USB bench sketch, with no sleep. It isn't compiled.
- [include/secrets.h](include/secrets.h) is gitignored: SSID (only used to find the channel), channel and CrowPanel MAC. See [include/secrets.example.h](include/secrets.example.h).
- The ESP-NOW payload and reply formats are documented in [README.md](README.md) under Software Requirements. Keep the payload at 250 bytes or less, and keep it in sync with the CrowPanel's `processPacket()`.

## Commands

Build, upload, and monitor go through PlatformIO (the VS Code extension or `pio` CLI):

- Build: `pio run -e esp32dev`
- Upload by USB: `pio run -e esp32dev -t upload --upload-port /dev/cu.usbserial-0001` (the LG monitor's port also shows up, so name the port)
- Upload over the air (queued on the CrowPanel, delivered on the node's next report): `CISTERN_ADMIN_PASS=... pio run -e ota -t upload`. See [how_to_update_OTA.md](how_to_update_OTA.md).
- Serial monitor: `pio device monitor`. Opening the port resets the board, which clears its RTC state.
- Clean: `pio run -t clean`
- Run unit tests (PlatformIO's Unity-based runner, native + on-device): `pio test`
- Run a single test environment: `pio test -e esp32dev -f <test_name>`

There is no separate lint step configured.

## Hardware Cautions

- Never power the node from USB and the battery at the same time. Turn the battery side off before plugging into a computer.
- Never disconnect a GND wire while power is connected. Take positive off first and put it back on last.
- The battery and solar dividers are 100 kΩ / 100 kΩ with no filter capacitor, so the battery reading relies on the trimmed-mean and smoothing in `readDividerVolts()` / `readPower()`.

## Layout conventions (PlatformIO)

- [src/](src/) — application sources; entry point is [src/main.cpp](src/main.cpp) with the standard Arduino `setup()` / `loop()`.
- [include/](include/) — project-wide headers.
- [lib/](lib/) — private libraries; each subdirectory under `lib/` is treated as its own library by PlatformIO's Library Dependency Finder. Prefer adding new modules here (e.g. `lib/sensor/`, `lib/wifi/`) rather than piling files into `src/`.
- [test/](test/) — PlatformIO/Unity tests.
- [platformio.ini](platformio.ini) — single source of truth for board, framework, build flags, and `lib_deps`. Add libraries via `lib_deps` rather than vendoring.
