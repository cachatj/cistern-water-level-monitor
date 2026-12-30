# Cistern Ultrasonic Reflection Fix, CSV Diagnostics & OTA Plan (Revised)

## Goal Description

Your outdoor node (`fw: f1cf3d08`) has been reporting **80–100% full** (`20–56 cm`) across 1,542 logged readings even though the real water surface has dropped to **~130 cm** (~10–20% full). Meanwhile, cold December weather and limited winter sunlight have drained the parallel 18650 cells from `72%` (`3.93 V`) down to `5–8%` (`3.59 V`).

This revised plan covers:
1. **Stage 1 firmware fixes on the outdoor node (`cistern-water-level-monitor`)** for the existing JSN-SR04T: `200 ms` inter-ping spacing, 9 pings + warm-up discard, `23.5 cm` blind zone, far-cluster selection, fixing the false-100% `nClose` bug, `20 min` default interval, and adding `d_min`/`d_max`/`n_good` ping diagnostics.
2. **CrowPanel CSV schema upgrade (`cistern-water-level-monitor-eink-display`)**: extend `/history.csv` with `d_min,d_max,n_good`, automatically migrate existing historical rows with empty (null) fields `,,,`, and display ping spread in the admin log table.
3. **Pre-OTA network transmission tests** against `192.168.251.113` (latency, packet loss, RSSI, HTTP throughput, ESP-NOW missed count) before performing any OTA update.
4. **Cold-to-warm (30°F → 60°F) indoor charging protocol** before charging or pulling the outdoor node OTA.
5. **Hardware upgrade reference** (for later only — no MaxBotix code will be pre-built now).

---

## Forensic Analysis: Current Settings & CSV Findings

### 1. Current Ultrasonic Read Settings (`src/main.cpp`)
In [src/main.cpp](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor/src/main.cpp#L35-L273):
- **Report interval:** `15 min` (`DEFAULT_INTERVAL_MIN = 15`), plus every `5 s` during a `60 s` BOOT display session.
- **Sampling method:** Fires **5 pings spaced `60 ms` apart** (`delay(60)`), `20 µs` trigger pulse, `60 ms` `pulseIn()` timeout.
- **Aggregation:** Takes the **median** (not arithmetic mean) of valid pings where `20.0 cm ≤ cm ≤ 191.5 cm`.
- **Level math:** `sensorToBottomCm = 134.0 + 27.5 = 161.5 cm`; `pct = round((161.5 - distCm) / 134.0 * 100)`.
- **Blind-zone bug (`src/main.cpp:263`):** `if (nClose > 0 || wasNearFull)` forces `LEVEL_FULL (100%)` and latches `rtcLevelFull = true` even when the tank was nowhere near full.

### 2. What the CSV Shows (Including Nighttime Transducer-Face Effects)
- **Wide-beam first-echo ceiling (`34–56 cm`, never > `62.1 cm`):** The JSN-SR04T's **60°–75° wide acoustic cone** (~150–180 cm wide at 130 cm depth) stops listening on the *first* echo it hears. Mounted on the wood circle under the concrete manhole cover, **center of the wood circle is the best lateral position** (moving it toward the outer rim would put it even closer to the concrete manhole wall/collar and worsen reflections). We will test the software fixes first before touching the mounting; if reflections persist afterward, checking whether the transducer face projects slightly *below* the concrete manhole collar is the next physical step.
- **Nighttime `20.1–21.7 cm` (100%) lockups — sensor face, NOT frozen cistern water:** Your underground cistern water stays well above freezing (~45–55°F). What gets cold at 30°F is the **JSN-SR04T transducer face itself** sitting right beneath the outdoor concrete manhole cover. Warm, humid air rising off the underground water condenses (and can form micro-frost near ≤32°F) directly on that cold transducer face, and cold piezo ceramic also rings slightly longer after transmitting. That pushes the blind-zone ringdown tail just past `20.0 cm` (`20.4–21.7 cm`), which passes `BLIND_ZONE_CM = 20.0f` and reports `100%` all night until morning sun warms the cover (e.g., `seq 1520–1537` locked at `20.8 cm`, then jumping to `34.4 cm` right at sunrise `seq 1538`).
- **Acoustic reverberation (`60 ms` ping spacing):** In a hard concrete box, sound reverberation bounces around for 80–150 ms. Spacing pings `60 ms` apart lets echoes from ping #1 bleed into pings #2–#5.

---

## Cold-to-Warm Indoor Protocol (30°F → 60°F)

> [!CAUTION]
> **Prevent condensation & sub-freezing Li-ion charging:**
> 1. **Before removing from the cistern:** Mark the lid position and record tape measurements from the **transducer face** to: (a) current water line, (b) overflow/full line, and (c) tank bottom while the tank is nearly empty (before your water delivery).
> 2. **Keep the IP67 lid CLOSED for 1.5–2 hours indoors** so the PCB and 18650 cells warm from 30°F to ~60°F *without* warm indoor air condensing onto cold electronics. *(If carrying the electronics unsealed, seal them in a Ziploc bag outdoors first and keep it sealed for 2 hours indoors.)*
> 3. **Charge only after warming above 32°F:** Once dry and at ~60°F, plug USB-C into the **TP4056** (not the ESP32) to charge the 18650 cells before pulling the outdoor node OTA. *(Do NOT pull an ~800 KB ESP-NOW OTA while the cells are at 5% — 35–40 s of continuous radio + flash write at 3.5 V risks a brownout.)*
> 4. **Never plug USB into the ESP32 while the battery/U3V16F5 5 V rail is connected.** Using OTA while on charged battery avoids touching the wiring at all.

---

## Pre-OTA Network Transmission Tests (Run Before Any Flash)

Both `platformio.ini` files currently point `[env:ota]` at `192.168.194.113`, whereas your CrowPanel is currently serving at **`192.168.251.113:8080`**. Before flashing either board over the air, we will run read-only network diagnostics from this computer:

1. **Reachability, latency & packet loss:**
   ```bash
   ping -c 10 192.168.251.113
   ```
   *Pass criteria:* `0%` packet loss and consistent RTT (typically `< 50 ms` average; spikes > 200 ms or packet loss indicate weak Wi-Fi and warrant checking signal before `espota`).
2. **CrowPanel health, RSSI & HTTP transfer speed:**
   ```bash
   curl -sS -u "admin:${CISTERN_ADMIN_PASS}" -w "\nHTTP %{http_code} | time=%{time_total}s | speed=%{speed_download} B/s\n" \
     http://192.168.251.113:8080/api/status
   ```
   Inspect `panel.rssi` (want `> -75 dBm`), `panel.heap_free`, `panel.sd_ok`, `node.missed`, and `node.last_seen`.
3. **Sustained payload transfer check (`/data.csv` download speed):**
   ```bash
   curl -sS -u "admin:${CISTERN_ADMIN_PASS}" -o /dev/null \
     -w "HTTP %{http_code} | bytes=%{size_download} | time=%{time_total}s | speed=%{speed_download} B/s\n" \
     http://192.168.251.113:8080/data.csv
   ```
   This downloads ~100 KB over the exact same HTTP/Wi-Fi link used for firmware upload, revealing real throughput and any stalling before we transmit a ~1.2 MB CrowPanel or ~800 KB node image.

---

## Proposed Changes

### 1. Indoor CrowPanel (`cistern-water-level-monitor-eink-display`)
*Deploy first (after network tests pass) so the new CSV columns and JSON fields are ready before the outdoor node updates.*

#### [MODIFY] [platformio.ini](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor-eink-display/platformio.ini)
- Update `upload_port` in `[env:ota]` from `192.168.194.113` to `192.168.251.113` (confirmed during the pre-OTA test).

#### [MODIFY] [cistern_shared.cpp](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor-eink-display/src/cistern_shared.cpp)
- Change fallback default `settings.intervalMin` from `15` to `20` (and we will also POST `interval_min: 20` to `/api/settings` so NVS updates immediately and pushes `int: 20` to the outdoor node).

#### [MODIFY] [main.cpp](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor-eink-display/src/main.cpp)
1. **Extend `DataRecord`:**
   ```cpp
   float dist_min_cm;   // -1.0 when unavailable (old firmware or no echo)
   float dist_max_cm;   // -1.0 when unavailable
   int8_t pings_good;   // -1 when unavailable
   ```
2. **Extend `CSV_HEADER` (13 → 16 columns):**
   ```cpp
   static const char *CSV_HEADER =
       "measured_on,water_surface_dist_cm,estimated_gallons,cistern_percentage,battery_percentage,temp_c,rain_tips,"
       "level_state,batt_v,solar_v,charging,seq,node_fw,d_min,d_max,n_good";
   ```
3. **Automatic historical CSV migration in `ensureCsvHeader()`:**
   - Read the first line of `/history.csv` (trimmed of `\r\n`).
   - If it already matches `CSV_HEADER`, return immediately (zero extra work on subsequent writes).
   - Otherwise, rewrite via `/history.tmp`:
     - Write the new 16-column `CSV_HEADER`.
     - For every existing data row (skipping an old `measured_on,...` header if present), trim `\r\n`, count commas, and pad missing trailing columns with empty (null) CSV fields (`,`) up to 15 commas (16 columns) — e.g., appending `,,,` to each 13-column historical row.
   - *(Using empty fields `,,,` is standard RFC 4180 CSV null representation so Excel, pandas, and `admin_page.h` parse historical rows cleanly without breaking numeric columns.)*
4. **Update `processPacket()` and `logDataToSD()`:**
   - Parse `doc["d_min"] | -1.0f`, `doc["d_max"] | -1.0f`, `doc["n_good"] | -1`.
   - In `logDataToSD()`, write `,d_min,d_max,n_good` when `pings_good >= 0` (leaving `d_min`/`d_max` blank when `< 0`, or writing `,,,` when `pings_good < 0` for legacy node firmware).
   - `loadTrendDataFromSD()` uses `sscanf` on the first 7 fields and continues working unchanged.

#### [MODIFY] [admin_page.h](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor-eink-display/src/admin_page.h)
- In `loadCsv()`, parse `dmin: c[13] ? +c[13] : NaN`, `dmax: c[14] ? +c[14] : NaN`, `ngood: c[15] !== undefined && c[15] !== '' ? +c[15] : NaN`.
- Add a **`Pings`** column to the last-50 log table showing `48.2–130.1 (7)` for new rows and `–` for historical null rows.

---

### 2. Outdoor Node (`cistern-water-level-monitor`)
*Deploy second (queued on CrowPanel via OTA, pulled once node is warmed & charged indoors).*

#### [MODIFY] [platformio.ini](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor/platformio.ini)
- Update the CrowPanel URL in `[env:ota]` `upload_command` from `192.168.194.113` to `192.168.251.113`.

#### [MODIFY] [main.cpp](file:///Users/jcachat/code_sandbox/cistern-water-level-monitor/src/main.cpp)
1. **Report interval default (`DEFAULT_INTERVAL_MIN`):** `15` → `20` minutes.
2. **Blind zone (`BLIND_ZONE_CM`):** `20.0f` → `23.5f` cm. Rejects the `20.1–22.7 cm` nighttime transducer-face condensation/ringdown band while staying below the `27.5 cm` full-water gap.
3. **Ultrasonic sampling (`readLevel()`):**
   - Fire **1 warm-up ping** (discarded) followed by **`9` pings spaced `200 ms` apart** (`delay(200)`) so concrete-box acoustic reverberation dies out between pings (~2.0 s total wake time for pings).
   - Sort valid pings (`23.5 cm ≤ cm ≤ maxValidCm()`), record `rd.distMinCm = good[0]`, `rd.distMaxCm = good[nGood - 1]`, and `rd.pingsGood = nGood`.
   - **Far-cluster selection (replaces plain median):** Walk the sorted valid pings to group readings within `5.0 cm` of each other. Pick the median of the **farthest cluster with ≥ 2 pings** (falling back to overall median if no cluster has ≥ 2 pings). Because wall/collar clutter is always *closer* than the water surface, this prefers consistent deeper water echoes over intermittent closer clutter while rejecting single-ping random outliers.
4. **Fix `nClose` false-100% bug in `readLevel()`:**
   - When `nGood == 0` (or `nClose > nGood`):
     ```cpp
     bool wasNearFull = rtcLevelFull || (rtcLastGoodCm > 0.0f && rtcLastGoodCm <= nearFullCm());
     bool bootNearFull = (rtcLastGoodCm < 0.0f && nClose >= 3);
     if ((nClose > 0 && (wasNearFull || bootNearFull)) || (nClose == 0 && wasNearFull)) {
       rd.level = LEVEL_FULL;
       rd.levelPct = 100;
       rtcLevelFull = true;
     } else {
       rd.level = LEVEL_ERROR;
       rd.levelPct = -1;
     }
     ```
   - Prevents a nighttime transducer-face condensation/ringdown burst from snapping a low tank to `100%`.
5. **Add diagnostics to ESP-NOW JSON (`sendReport()`):**
   - Include `"d_min"`, `"d_max"`, and `"n_good"` (~190 bytes total, well within ESP-NOW's 250-byte cap).
   - Log `min/max/n_good` to Serial as well.

---

## Future Hardware Reference (No Code Pre-Built Now)

If Stage 1 diagnostics confirm that `d_max` is still capped at ~40–60 cm inside the concrete box (meaning 100% of the JSN-SR04T's wide 60°–75° beam is masked before reaching 130 cm), our next step after inspecting the lid collar will be a **MaxBotix MB7389 (HRXL-MaxSonar-WRMT)** (~$100–$115, ~11° narrow beam, *Largest-Target* tank clutter rejection, built-in temp compensation, drop-in onto your existing 4-wire junction board `5V`/`GND`/`D5`/`1C`→divider→`D18`). Note: buy **MB7389** (NOT MB7386). We will only add MB7389 firmware support if/when you decide to order it.

---

## Verification Plan

### Pre-OTA Network Checks
1. Run `ping`, `/api/status`, and `/data.csv` speed checks against `http://192.168.251.113:8080` and review RSSI/loss/throughput with you before pushing OTA.

### Build Verification
1. Build CrowPanel firmware:
   ```bash
   /Users/jcachat/.platformio/penv/bin/pio run -d /Users/jcachat/code_sandbox/cistern-water-level-monitor-eink-display
   ```
2. Build Outdoor Node firmware:
   ```bash
   /Users/jcachat/.platformio/penv/bin/pio run
   ```
3. Verify worst-case outdoor JSON payload stays strictly `< 250` bytes.

### Deployment & Functional Verification
1. **CrowPanel OTA:** Upload via `pio run -e ota -t upload` (or admin page), confirm new `fw` hash, confirm `/data.csv` downloads with the new 16-column header and `,,,` on all historical rows, and confirm charts + last-50 log table render cleanly.
2. **Set interval to 20 min:** Update `interval_min` to `20` via the admin page.
3. **Outdoor Node OTA (after 2-hour indoor warmup & TP4056 charge):** Queue via `pio run -e ota -t upload`, press **BOOT** on the node, verify OLED shows `Updating 0..100%` and restarts into the new `fw` hash.
4. **Indoor bench test:** Point probe at a wall at ~`35 cm`, ~`80 cm`, and ~`130 cm`; verify `distance`, `d_min`, `d_max`, and `n_good` in the admin table. Hold a hand `< 23 cm` immediately after reading `130 cm` and confirm `LEVEL_ERROR` (`no echo`) instead of `100% full`.
5. **Field test at cistern (before water delivery):** Reinstall centered on the wood lid, press **BOOT**, and check `distance`, `d_min`, and `d_max` against your manual tape measurement (~`130 cm`).
