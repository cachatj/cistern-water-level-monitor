# Walkthrough: Ultrasonic Filtering, 16-Column CSV Migration & CrowPanel OTA

## Pre-OTA Network Transmission Tests (`192.168.251.113`)

Before modifying or flashing either device, we benchmarked the live network path:

| Check | Result | Assessment |
|---|---|---|
| `ping -c 10 192.168.251.113` | `10/10` received (`0.0%` loss), RTT `40.5 / 121.4 / 314.1 ms` | No drops; jitter caused by `-77 dBm` Wi-Fi RSSI |
| `GET /api/status` | `HTTP 200` in `0.089 s` (`panel.rssi: -77 dBm`, `heap_free: 185 KB`, `sd_ok: true`) | Healthy; outdoor ESP-NOW link had `1,423` packets with only `1` missed (`99.93%`) |
| `GET /data.csv` | `HTTP 200`, `105,737 bytes` in `1.167 s` (**`88.5 KB/s`**) | Plenty of throughput for TCP HTTP OTA |

---

## Changes Made

### 1. Indoor CrowPanel (`cistern-water-level-monitor-eink-display`) — Built, Flashed & Verified
- [platformio.ini](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor-eink-display/platformio.ini): Updated `[env:ota]` `upload_port` from `192.168.194.113` → `192.168.251.113`.
- [src/cistern_shared.cpp](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor-eink-display/src/cistern_shared.cpp): Updated fallback default `settings.intervalMin` from `15` → `20`.
- [src/main.cpp](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor-eink-display/src/main.cpp):
  - Extended `DataRecord` and `CSV_HEADER` from 13 → 16 columns (`...,node_fw,d_min,d_max,n_good`).
  - Upgraded `ensureCsvHeader()` to migrate existing microSD CSV files in-place via `/history.tmp` (with rollback protection if open fails), padding historical 13-column rows with empty (null) trailing fields `,,,`.
  - Updated `processPacket()` and `logDataToSD()` to parse and write `d_min`, `d_max`, and `n_good` (leaving empty/null fields when missing).
- [src/admin_page.h](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor-eink-display/src/admin_page.h): Parsed columns `13–15` in `loadCsv()` and added a **`Pings`** column (`min–max (n)`, or `–` for historical rows) to the last-50 log table.

### 2. Outdoor Node (`cistern-water-level-monitor`) — Built & Ready to Queue
- [platformio.ini](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor/platformio.ini): Updated `[env:ota]` upload URL to `http://192.168.251.113:8080/api/node/firmware`.
- [src/main.cpp](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor/src/main.cpp):
  - Raised `BLIND_ZONE_CM` from `20.0f` → `23.5f` to reject the `20.1–22.7 cm` nighttime transducer-face condensation/ringdown band while staying below the `27.5 cm` full-water gap.
  - Changed `DEFAULT_INTERVAL_MIN` from `15` → `20`.
  - Upgraded `readLevel()` to fire 1 warm-up ping (discarded) + **`9` pings spaced `200 ms` apart** (`PING_SPACING_MS = 200`) so concrete-box reverberation decays between pings.
  - Replaced plain median with **far-cluster selection** (picks the median of the farthest cluster of `≥ 2` pings within `5.0 cm`, falling back to overall median).
  - Fixed the `nClose` blind-zone bug so close condensation/ringdown glitches report `LEVEL_ERROR` instead of snapping a low tank to `100% full`.
  - Added `d_min`, `d_max`, and `n_good` to `Readings`, Serial logs, and the ESP-NOW JSON payload (~190 bytes, safely under ESP-NOW's 250-byte limit).

---

## Validation Results

| Step | Result |
|---|---|
| Local CSV backup | Saved `105,737 bytes` (`1,642` lines) to `scratch/cistern_history_backup.csv` |
| Build CrowPanel (`esp32-s3-devkitc-1`) | **PASS** — `1,371,664 bytes` (Flash `41.0%`, RAM `26.4%`, `fw: c992dde4`) |
| Build Outdoor Node (`esp32dev`) | **PASS** — `812,912 bytes` (Flash `61.5%`, RAM `13.9%`, `fw: 88d848fd`) |
| CrowPanel HTTP OTA (`POST /api/update`) | **PASS** — `HTTP 200` in `11.7 s`, rebooted cleanly into `fw: c992dde4` |
| microSD CSV Migration (`GET /data.csv`) | **PASS** — All **`1,642`** lines preserved, `distinct_col_counts = {16}`, historical rows padded with `,,,` |
| Admin Settings Update (`POST /api/settings`) | **PASS** — `interval_min` set to `20`, `cv` bumped to `4` |

---

## Additional CrowPanel Reliability Fixes (`fw: f701e2b6`)
During the outdoor node OTA attempt, two CrowPanel issues were identified and resolved via HomeSpan `espota`:
- Added `WiFi.setSleep(false)` on boot and after `homeSpan.begin()` so the Wi-Fi modem stays awake for incoming ESP-NOW packets and OTA chunks (ping RTT dropped from `121 ms` → `27 ms`).
- Deferred slow `processPacket()` work (SD trend scan + e-paper refresh) while an ESP-NOW OTA offer or chunk transfer is active (`otaOfferAt` / `transferring`), preventing chunk `0` timeouts.
- Made `adminWebBegin()` unconditional (and extended initial Wi-Fi wait to 20 s) so port `8080` always starts even if Wi-Fi finishes connecting via HomeSpan.

## Final Verification Results

| Check | Result |
|---|---|
| CrowPanel live firmware | **PASS** — `fw: f701e2b6` (`192.168.251.113:8080`, `rssi: -53 dBm`, `sd_ok: true`) |
| Outdoor Node ESP-NOW OTA | **PASS** — `last_result: "updated to 88d848fd"`, `fw: 88d848fd`, `cv: 4` (`20 min`), `missed: 0` |
| Battery & charging telemetry | **PASS** — `55%` (`3.85 V`), `charging: true`, `solar_v: 4.56 V` |
| 16-column CSV integrity | **PASS** — `1,648` lines, all `16` columns (`,,,` on historical rows, `d_min,d_max,n_good` populated on new rows) |

## Next Steps (Bench Check & Reinstall at Cistern)
1. **Quick indoor bench check:** Point the probe across the room (> 30 cm, e.g. at a wall ~100–130 cm away), wait for OLED to sleep, press **BOOT**, and verify `distance`, `d_min`, `d_max`, and `n_good` (out of 9) appear cleanly in the CrowPanel admin table (`Pings` column).
2. **Finish charging:** Let the TP4056 finish charging the 18650s to ~90–100% (`~4.1–4.2 V`).
3. **Reinstall at cistern (before water delivery):** Mount centered on the wood lid, press **BOOT**, and compare `distance`, `d_min`, and `d_max` against your manual tape measurement (~130 cm) to confirm whether the software fixes resolve the concrete-box echoes or if a narrow-beam MaxBotix MB7389 is needed.
