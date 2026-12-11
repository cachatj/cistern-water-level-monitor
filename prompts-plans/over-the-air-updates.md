# OTA updates + CrowPanel admin panel

> **Status (Dec 11, 2026): implemented and tested on hardware.** One change from this plan: node updates go **over ESP-NOW, not HTTP**.
>
> The router puts the node (192.168.251.x) and the CrowPanel (192.168.194.x) on different subnets and blocks traffic between them, so the node couldn't download `node.bin` over Wi-Fi. Now the CrowPanel's reply carries `"cmd":"update","size":N,"md5":...`. The node pulls the image in 240-byte chunks (`'R'` request, `'C'` chunk, `'E'` abort) and never joins Wi-Fi, so it no longer needs `WIFI_PASSWORD`.
>
> Other details that differ from the plan:
> - The microSD pins were wrong: they're CS 10, SCK 39, MOSI 40, MISO 13, and GPIO 42 HIGH powers the slot.
> - The CSV header needed `ensureCsvHeader()`.
> - The pio `ota` env needs `${sysenv.CISTERN_ADMIN_PASS}`.
>
> For the current procedure, see [../how_to_update_OTA.md](../how_to_update_OTA.md). The rest of this file is the original plan, kept for reference.

## Context

Today the only way to update either board is a USB cable, which won't be practical once the node is sealed in the box at the cistern. There's also no way to see the node's health or the logged history, other than the e-paper screen and the serial monitor.

Goals:
- OTA firmware updates for both the outdoor node and the CrowPanel.
- A lightweight admin web page on the LAN showing:
  - status for the node and the CrowPanel
  - battery
  - log table and charts, including daily water in and water out
  - a CSV download of everything on the microSD card
- Remote calibration settings.

**Where it runs.** The admin page is served by the **CrowPanel** (ESP32-S3). It's always on, on Wi-Fi, and has the SD card with all the readings. The node can't host it, because it deep-sleeps and never joins Wi-Fi.

**Decisions made:**
- **Node updates are pulled through the CrowPanel.** You upload the node's .bin on the admin page. On the next report, the CrowPanel replies "update". The node joins Wi-Fi, downloads the file over HTTP, flashes it and restarts.
- **The admin page can change:**
  - tank calibration (sensor gap, capacity)
  - report interval
  - rain mm per tip
  - firmware for both boards

**Constraints found:**
- HomeSpan uses port 80 for HomeKit (`tcpPortNum`), so the admin page goes on **port 8080**.
- Flash space:
  - node: 794 KB used, OTA slots 1.25 MB (esp32dev `default.csv`)
  - CrowPanel: 1.28 MB used, OTA slots 3.3 MB (`default_8MB.csv`)
  - Both fit, and no partition changes are needed.
- ESP-NOW payloads max out at 250 bytes. The node report is about 150 bytes today, with room for about 60 more.
- Node OTA needs the microSD card, which arrives tomorrow.
- CrowPanel `onDataRecv()` does SD writes and a multi-second e-paper refresh inside the Wi-Fi callback. With a web server also reading the SD card, that has to move to the main loop.

## Design

### Node ↔ CrowPanel protocol (one extra message per report)

1. **The node reports as now, plus three fields:** `fw` (8-character prefix of `ESP.getSketchMD5()`, cached in RTC), `cv` (applied config version) and `ota` (`"ok"` / `"fail:<code>"` / omitted).
2. **The CrowPanel replies immediately from the receive callback** with a pre-built buffer (under 250 bytes). It's rebuilt by the web handlers whenever settings or pending firmware change:
   `{"cv":3,"gap":15.0,"int":15,"cmd":"update","url":"http://<ip>:8080/node.bin","md5":"<full>"}`
   `cmd` is omitted when there's no update.
3. **The node waits up to 300 ms after its ACK for the reply.**
   - If `cv` has changed, it saves `gap` and `int` to NVS (`Preferences`) and RTC, so the settings survive power loss.
   - If there's an `update` and the md5 differs from its own, it runs the update path.
4. **The CrowPanel clears the pending update** when the node reports a `fw` matching the uploaded md5. After 3 failed attempts it gives up, so a bad file can't drain the battery.

**Sensor gap is 25–30 cm (measured by the user).**
- The default `gap` becomes **27.5 cm**, replacing the 15 cm placeholder in the flashed firmware. `SENSOR_TO_BOTTOM_CM` becomes about 161.5 cm.
- A full tank now reads about 27 cm, outside the 20 cm blind zone, so a full tank normally gives a real echo. The "under 20 cm = full" rule then only covers overflow.
- Make `NEAR_FULL_CM` relative: `gap + 10 cm`, instead of the fixed 35 cm. No echo then counts as full only if the last good reading was within about 10 cm of the full line.
- The admin page's live distance check lets you fine-tune the gap at install.

The level math stays on the node, because the full and no-echo rules need its RTC history. Only `gap` and the interval go to the node. Capacity and mm per tip are display conversions on the CrowPanel side.

### Outdoor node (`cistern-water-level-monitor`)

- `src/main.cpp`:
  - Replace the constants `SENSOR_ABOVE_FULL_CM` and `REPORT_INTERVAL_MIN` with `cfgGapCm` / `cfgIntervalMin`. They're loaded from NVS at power-up and kept in RTC, with the current values as defaults.
  - `sendReport()` adds the `fw`/`cv`/`ota` fields and calls a new `waitForReply()`.
  - Re-register the receive callback in `startEspNow()`.
- New `lib/node_ota/node_ota.{h,cpp}` (following the CLAUDE.md lib/ convention): `bool runPullUpdate(url, md5)` does the following:
  - `WiFi.begin(WIFI_SSID, WIFI_PASSWORD)`, with a 20 s timeout.
  - `HTTPUpdate` with an md5 check, through the `x-MD5` header sent by the CrowPanel.
  - Restart on success. On failure, store the error code in RTC for the next report.
  - The OLED shows "Updating…" if a display session is active.
- `include/secrets.h` and `secrets.example.h`: add `WIFI_PASSWORD` and `CROWPANEL_ADMIN_PASS`.
- `platformio.ini`: add `[env:ota]`, which builds the same firmware and uses `upload_protocol = custom` to `curl -u admin:${sysenv.CISTERN_ADMIN_PASS} -F firmware=@$SOURCE http://<crowpanel>:8080/api/node/firmware`. `pio run -e ota -t upload` then queues a node update in one step.
- Reuse the existing `startEspNow()`, `findRouterChannel()`, `sendBuffer()` and `drawStatus()`.

### CrowPanel (`cistern-water-level-monitor-eink-display`)

- **`src/main.cpp`:**
  - `onDataRecv()` only does three things: parse the JSON into a struct, `esp_now_send` the prepared reply (adding the node as a peer on first contact), and `xQueueSend` to the loop.
  - Everything it does today moves to `processPacket()`, called from `loop()`: state update, SD log, trend reload, e-paper redraw and HomeKit.
- **Settings:** `Preferences` namespace `cistern` stores gap, interval, capacity, mm per tip, config version, pending node md5 and attempt count.
  - Replace the hard-coded `1600` and `INCHES_PER_TIP` (`loadTrendDataFromSD()`) with these settings.
- **CSV:** append `level_state,batt_v,solar_v,charging,seq,node_fw` to the header and to `logDataToSD()`.
  - The existing `sscanf` in `loadTrendDataFromSD()` still reads the first 7 fields unchanged.
  - The card is new, so there's no old file to migrate.
- **New `src/admin_web.{h,cpp}`**, a `WebServer` on 8080 with basic auth (`ADMIN_USER`/`ADMIN_PASS` from `secrets.h`). `handleClient()` runs in `loop()` next to `homeSpan.poll()`. Routes:
  - `GET /`: the admin page, from `src/admin_page.h`, a raw-string HTML/CSS/JS file of about 20 KB. It has no external libraries, so it works without internet.
  - `GET /api/status`:
    - node: last packet fields, last seen, seq gaps (missed reports), fw, config applied or pending, OTA state
    - CrowPanel: IP, RSSI, uptime, free heap, SD used/free, firmware md5
  - `GET /data.csv`: streams the whole log file (`streamFile`). The page also uses this for its charts.
  - `POST /api/settings`: validates, saves to NVS, bumps the config version and rebuilds the reply buffer.
  - `POST /api/node/firmware`: uploads to `/node.bin` on SD, computes its md5 and marks the update pending.
  - `GET /node.bin`: no auth (the node fetches it), sends the `x-MD5` header.
  - `POST /api/update`: CrowPanel self-update through the `Update` library, then restarts.
- **`homeSpan.enableOTA(ADMIN_PASS)`**, plus `[env:ota]` with `upload_protocol = espota`, so `pio run -e ota -t upload` works for the CrowPanel too.
  - Also `homeSpan.setWifiCredentials(WIFI_SSID, WIFI_PASSWORD)`, which clears the "credentials not found" warning.
  - Also `setHostNameSuffix("")`, giving a stable `.local` name. Confirm the exact hostname on the serial log at first boot.
- **Admin page contents:**
  - status cards: node, battery (% and V, charging), link, CrowPanel
  - charts, drawn as vanilla SVG:
    - tank % over time, with 7/30/90-day range buttons
    - daily water **in** and **out** in gallons (bars), with daily rain
    - battery voltage
  - the last 50 log rows
  - a **Download CSV** button
  - a settings form
  - two firmware upload boxes, one per board
- **Water in and out:** computed in the browser from the CSV.
  - Smooth the gallon series with a rolling median of 5, then take the deltas between readings.
  - Changes under 1% count as noise and are ignored. Rises add to "in" and drops add to "out", summed per day.
  - This assumes vertical tank walls, so gallons are proportional to depth.

## Build order (each step flashed over USB and checked before the next)

1. CrowPanel: queue refactor, CSV columns, NVS settings. The behavior should look unchanged.
2. CrowPanel: web server, admin page, CSV download, settings form.
3. CrowPanel OTA: browser upload and espota. Test by updating it without USB.
4. Node: reply handling and NVS config. Change the interval and gap from the page.
5. Node pull OTA: upload a node .bin from the page and watch it update on its next report. Needs the SD card.

## Verification

- `pio run` passes for both projects at every step, and flash use stays under the slot size.
- Step 1: press BOOT on the node. The CrowPanel e-paper updates as before, and the SD CSV gets a row with the new columns.
- Step 2: browse to `http://<crowpanel-ip>:8080/` (it asks for a password). Check:
  - The status matches the OLED.
  - The CSV downloads and opens in a spreadsheet app.
  - The charts render, and the water in/out bars appear after a test fill or drain, for example by moving the sensor's target.
- Step 3: change a visible string in the CrowPanel firmware, then upload it through the page. Repeat with `pio run -e ota -t upload`. Confirm the board restarts with the change, HomeKit still works, and the SD log is intact.
- Step 4: set the interval to 2 min in the page and press BOOT on the node. Over the serial log, the node prints the new config and sleeps about 120 s. The page shows "config applied" (cv matches).
- Step 5: build the node, then run `pio run -e ota -t upload`. The page shows "update pending". Then either press BOOT or wait for the next report. The serial log shows the Wi-Fi connect, the download, the restart and a new `fw`, and the page shows "up to date". Failure test: upload a truncated .bin. The md5 check rejects it, the node keeps its old firmware, and it gives up after 3 attempts.
- Run the node on battery (not USB) for at least one OTA, to confirm the Wi-Fi connect and flash write don't brown out the boost.
