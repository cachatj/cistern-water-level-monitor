# Cistern Monitor Build Plan: Outdoor Node

This plan follows the README (rev 3 wiring). The node measures **water level** (JSN-SR04T ultrasonic) and **rainfall** (MISOL tipping bucket), plus battery voltage and whether the panel is charging the cells. Readings go to the indoor CrowPanel over ESP-NOW. The CrowPanel is the only device on the home Wi-Fi network. It shows the readings and passes them on to Apple Home. There is no temperature sensor.

A 0.96" OLED stays inside the outdoor box as a **status display**. You can check the node there without a computer. It shows:
*   **Dist:** distance to the water, in cm.
*   **Batt:** battery %. It flashes while the panel is charging the cells.
*   **WiFi:** the network name when the CrowPanel is receiving the node's readings, or None when it isn't.

**Current phase: Phase 06, enclosure and install.** Phases 01–05 are done. The field firmware, admin page and OTA updates are in place. See [../README.md](../README.md) and [../how_to_update_OTA.md](../how_to_update_OTA.md).

## Parts Status

| Status | Parts |
|---|---|
| In hand | ELEGOO ESP32 (on 30-pin screw-terminal adapter), CrowPanel 5.79" e-paper, JSN-SR04T-V3.0, MISOL rain gauge, 0.96" OLED, EverExceed 5 W panel, TP4056 USB-C (protected), RTHIEAI IP67 box, PG7 glands, EPLZON mini boards, DEYUE resistor kit, Dupont jumpers |
| Ordered | 2× 18650 cells, 2-slot parallel holder, Pololu U3V16F5 5 V boost regulator |
| Still needed | Half-size (400-point) solderless breadboard, e.g. Adafruit #64 |

| Phase | What | Needs |
|---|---|---|
| 01 | USB bench test of every sensor and the status display | Parts in hand + breadboard |
| 02 | Home network and ESP-NOW link | Router access, CrowPanel (can run now) |
| 03 | Field power stage and solar sense on the bench | Cells, holder, U3V16F5 |
| 04 | Solder the junction board | Phases 01 and 03 passing |
| 05 | Field firmware: deep sleep, rain wake, ESP-NOW, status display | Phases 02 and 04 |
| 06 | Enclosure and install at the cistern | Phase 05 |

## Pin Map

Wire to the **labels printed next to the screw terminals**. Firmware uses the GPIO number, which matches the D number on this board.

| Terminal | GPIO | Spot | Connects to |
|---|---|---|---|
| D5 | 5 | R8 | JSN-SR04T Trig (direct) |
| D18 | 18 | R7 | JSN-SR04T Echo through the divider |
| D27 | 27 | L10 | Rain gauge switch, 10 kΩ pull-up to 3V3 |
| D34 | 34 | L4 | Battery divider midpoint |
| D35 | 35 | L5 | Solar-sense divider midpoint (field build, from Phase 03) |
| D21 / D22 | 21 / 22 | R5 / R2 | OLED SDA / SCL (status display, bench and field) |
| VIN | — | L15 | 5 V rail |
| 3V3 | — | R15 | 3.3 V rail |
| GND | — | L14, R14 | Ground |

Spot counts **labeled** terminals from the antenna end: L = left block, R = right block. Each terminal block has one extra unlabeled screw at the top. Leave it empty.

The **BOOT** button on the ESP32 (GPIO 0) turns the status display on in the field. It needs no wiring.

---

## Phase 01: USB-Powered Bench Testing

Goal: prove every sensor and the status display work on the desk under USB power, before any soldering or field power.

### Step 1: Configure PlatformIO (`platformio.ini`)

```ini
[env:esp32dev]
platform = espressif32
board = esp32dev
framework = arduino
monitor_speed = 115200
lib_deps =
    adafruit/Adafruit SSD1306 @ ^2.5.7
    adafruit/Adafruit GFX Library @ ^1.11.5
    bblanchon/ArduinoJson @ ^6.21.3
```

### Step 2: Assemble the Bench Hardware

#### 0. Check the Terminal Adapter

Set the multimeter to continuity. Touch each terminal you will use (D5, D18, D21, D22, D27, D34, VIN, 3V3, GND) and then its pin on the ESP32 itself. Each pair should beep. This catches a label shifted by one on the adapter. Check D35 the same way now, so it's done before Phase 03.

#### 1. Set Up the Breadboard Rails

Keep the ESP32 on its screw-terminal adapter beside the breadboard. Run jumper wires from the labeled terminals to the breadboard.

*   **5V rail:** ESP32 **VIN** (`L15`) → the + strip on one side. Over USB, VIN carries about 4.7–5.0 V. Mark this strip with tape.
*   **3.3V rail:** ESP32 **3V3** (`R15`) → the + strip on the other side.
*   **GND:** ESP32 **GND** (`L14` or `R14`) → the − strip. Add a short jumper between the two − strips so both sides share ground.
*   Never plug anything from the 5V strip into the 3V3 strip. 5 V on the 3V3 pin can damage the ESP32 and the OLED.

#### 2. Wire the JSN-SR04T Ultrasonic Sensor

*   **Power:** `5V` → 5V rail, `GND` → GND rail.
*   **Trig:** `Trig` → ESP32 **D5** (`R8`) directly. The ESP32's 3.3 V reads as HIGH on the sensor.
*   **Echo (divider required):** Powered at 5 V, Echo sends 5 V pulses, and ESP32 pins take 3.3 V at most.
    1. `Echo` → one end of a **1 kΩ** resistor.
    2. The other end of the 1 kΩ → a breadboard junction. Run a jumper from that junction to ESP32 **D18** (`R7`).
    3. From the same junction to GND, place a **2.2 kΩ** and a **22 kΩ** side by side (in parallel). Together they make exactly 2.0 kΩ, so D18 sees about 3.3 V.
*   Never connect Echo straight to D18.

#### 3. Wire the MISOL Rain Gauge

*   Cut off the RJ11 plug. Set the multimeter to continuity and tip the bucket to find the two switch wires, normally the center pair.
*   **Switch wire A** → GND rail.
*   **Switch wire B** → ESP32 **D27** (`L10`).
*   Add a **10 kΩ pull-up** from D27 to the 3.3V rail. It holds the pin HIGH, including during deep sleep later.

#### 4. Wire the OLED Status Display (SSD1306, I2C)

This is the same display, wired the same way, that goes in the outdoor box.

*   **Power:** `VCC` → 3.3V rail, `GND` → GND rail.
*   **I2C:** `SDA` → ESP32 **D21** (`R5`), `SCL` → ESP32 **D22** (`R2`).
*   Most of these OLED modules already have I2C pull-up resistors. If the display does not start, add a 4.7 kΩ from SDA to 3V3 and another from SCL to 3V3 (both in the kit).

#### 5. Build the Battery-Sense Stand-In (Check Before Connecting)

*   **100 kΩ** from the 5V rail → a junction. A second **100 kΩ** from that junction → GND.
*   **Multimeter check:** Measure from the junction to GND. It should read about 2.4–2.5 V and **must be under 3.3 V**. Write the reading down.
*   Only then run a jumper from the junction to ESP32 **D34** (`L4`).

D35 (solar sense) stays unconnected until Phase 03.

### Step 3: Flash the Bench Code

Replace `src/main.cpp` with this. It runs the sensors without deep sleep and draws the same status screen the field build will use.
*   The **WiFi** line reads None for now. It shows the network name once the ESP-NOW link is part of the firmware (Phase 05).
*   The rain count goes to the Serial Monitor only. The status display doesn't show rain.

```cpp
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// Pins (board labels in comments)
const int TRIG_PIN  = 5;   // D5
const int ECHO_PIN  = 18;  // D18, via 1k / (2.2k || 22k) divider
const int RAIN_PIN  = 27;  // D27, 10k pull-up to 3V3
const int BATT_PIN  = 34;  // D34, 100k / 100k divider (input-only pin)
const int SOLAR_PIN = 35;  // D35, 100k / 100k divider from TP4056 IN+ (input-only pin)

// D35 gets wired in Phase 03. Until then it floats and reads garbage, so leave this false.
const bool SOLAR_SENSE_WIRED = false;

const float MM_PER_TIP      = 0.3f;     // MISOL spec; calibrate with a measured pour
const float SOUND_CM_PER_US = 0.0343f;  // speed of sound at ~20 C; calibrate at install
const float BLIND_ZONE_CM   = 25.0f;    // JSN-SR04T can't measure closer than this

// Charging = the panel is producing AND the cells aren't full yet.
const float PANEL_ON_V  = 4.5f;
const float BATT_FULL_V = 4.15f;

// Name shown on the WiFi line. Phase 01 has no radio link, so it stays "None".
// The field firmware (Phase 05) sets it to WIFI_SSID while the CrowPanel ACKs.
const char *linkName = nullptr;

// ---- Rain gauge --------------------------------------------------------
// Count one tip per switch closure. The switch stays closed for a few hundred
// ms and bounces on release, so the counter only re-arms after the pin has
// been HIGH (switch open) for 50 ms.
volatile uint32_t rainTipCount = 0;
volatile bool rainArmed = true;
bool waitingForRelease = false;
unsigned long releaseStart = 0;

void IRAM_ATTR handleRainTip() {
  if (rainArmed) {
    rainTipCount++;
    rainArmed = false;
  }
}

void serviceRainGauge() {
  if (rainArmed) return;
  if (digitalRead(RAIN_PIN) == HIGH) {
    if (!waitingForRelease) {
      waitingForRelease = true;
      releaseStart = millis();
    } else if (millis() - releaseStart >= 50) {
      waitingForRelease = false;
      rainArmed = true;
    }
  } else {
    waitingForRelease = false;
  }
}

// ---- Ultrasonic --------------------------------------------------------
float readDistanceOnceCm() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(5);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(20);                                // JSN-SR04T needs a 20 us trigger
  digitalWrite(TRIG_PIN, LOW);

  unsigned long us = pulseIn(ECHO_PIN, HIGH, 60000UL);  // 60 ms covers the 6 m maximum
  if (us == 0) return -1.0f;
  float cm = us * SOUND_CM_PER_US / 2.0f;
  return (cm < BLIND_ZONE_CM) ? -1.0f : cm;
}

// Median of 5 pings, 60 ms apart, to reject the occasional bad echo.
float readDistanceCm() {
  float r[5];
  int n = 0;
  for (int i = 0; i < 5; i++) {
    float d = readDistanceOnceCm();
    if (d > 0) r[n++] = d;
    delay(60);
  }
  if (n == 0) return -1.0f;
  for (int i = 1; i < n; i++) {                         // insertion sort
    float k = r[i];
    int j = i - 1;
    while (j >= 0 && r[j] > k) { r[j + 1] = r[j]; j--; }
    r[j + 1] = k;
  }
  return r[n / 2];
}

// ---- Battery and solar ---------------------------------------------------
// Average 16 calibrated ADC readings, then undo the 2:1 divider.
float readDividerVolts(int pin) {
  uint32_t sumMv = 0;
  for (int i = 0; i < 16; i++) {
    sumMv += analogReadMilliVolts(pin);
    delay(2);
  }
  return (sumMv / 16.0f) * 2.0f / 1000.0f;
}

// 18650 resting voltage -> approximate charge left. It reads high while
// charging and low under load, which is fine for a status display.
const float BATT_V[]   = {3.00f, 3.45f, 3.68f, 3.74f, 3.77f, 3.79f, 3.82f, 3.87f, 3.92f, 3.98f, 4.06f, 4.20f};
const int   BATT_PCT[] = {0,     5,     10,    20,    30,    40,    50,    60,    70,    80,    90,    100};
const int   BATT_N     = sizeof(BATT_PCT) / sizeof(BATT_PCT[0]);

int batteryPercent(float v) {
  if (v <= BATT_V[0]) return 0;
  if (v >= BATT_V[BATT_N - 1]) return 100;
  for (int i = 1; i < BATT_N; i++) {
    if (v < BATT_V[i]) {
      float f = (v - BATT_V[i - 1]) / (BATT_V[i] - BATT_V[i - 1]);
      return (int)lroundf(BATT_PCT[i - 1] + f * (BATT_PCT[i] - BATT_PCT[i - 1]));
    }
  }
  return 100;
}

// ---- Readings and status display -----------------------------------------
float distCm = -1.0f;
float battV  = 0.0f;
float solarV = 0.0f;
bool charging = false;

void takeReadings() {
  distCm = readDistanceCm();
  battV  = readDividerVolts(BATT_PIN);
  solarV = SOLAR_SENSE_WIRED ? readDividerVolts(SOLAR_PIN) : 0.0f;
  charging = SOLAR_SENSE_WIRED && solarV >= PANEL_ON_V && battV < BATT_FULL_V;

  uint32_t tips = rainTipCount;
  if (distCm < 0) Serial.print("Dist: no echo | ");
  else            Serial.printf("Dist: %.1f cm | ", distCm);
  Serial.printf("Batt: %.2f V (%d%%) | Solar: %.2f V%s | Rain: %.1f mm (%lu tips)\n",
                battV, batteryPercent(battV), solarV, charging ? " charging" : "",
                tips * MM_PER_TIP, (unsigned long)tips);
}

// 128 x 64 px. Size-1 text is 6 x 8 px per character, size 2 is 12 x 16.
void drawStatus(bool blinkOn) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  display.setTextSize(1); display.setCursor(0, 4);  display.print("Dist");
  display.setTextSize(2); display.setCursor(34, 0);
  if (distCm < 0) display.print("no echo");
  else            display.printf("%.1fcm", distCm);

  display.setTextSize(1); display.setCursor(0, 26); display.print("Batt");
  if (!charging || blinkOn) {                          // the value flashes while charging
    display.setTextSize(2); display.setCursor(34, 22);
    display.printf("%d%%", batteryPercent(battV));
    display.setTextSize(1); display.setCursor(94, 26);
    display.printf("%.2fV", battV);
  }

  display.setTextSize(1); display.setCursor(0, 44); display.print("WiFi");
  const char *wifi = linkName ? linkName : "None";
  if (strlen(wifi) <= 15) display.setCursor(34, 44);   // fits beside the label
  else                    display.setCursor(0, 56);    // long names get their own line
  display.print(wifi);

  display.display();
}

void setup() {
  Serial.begin(115200);

  pinMode(TRIG_PIN, OUTPUT);
  digitalWrite(TRIG_PIN, LOW);
  pinMode(ECHO_PIN, INPUT);
  pinMode(RAIN_PIN, INPUT_PULLUP);  // external 10k does the real work
  attachInterrupt(digitalPinToInterrupt(RAIN_PIN), handleRainTip, FALLING);

  Wire.begin(21, 22);               // D21 = SDA, D22 = SCL
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("SSD1306 not found at 0x3C - check wiring");
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Cistern node");
  display.display();
}

void loop() {
  serviceRainGauge();

  static unsigned long lastRead = 0, lastBlink = 0;
  static bool blinkOn = true;
  if (millis() - lastRead >= 1000) {
    lastRead = millis();
    takeReadings();
  }
  if (millis() - lastBlink >= 500) {
    lastBlink = millis();
    blinkOn = !blinkOn;
    drawStatus(blinkOn);
  }
  delay(5);
}
```

The screen layout (128 × 64 px):

| Line | Label | Value |
|---|---|---|
| Top | Dist | Distance in large text, e.g. `123.4cm`, or `no echo` |
| Middle | Batt | Battery % in large text, with the voltage in small text after it. Flashes about once a second while charging. |
| Bottom | WiFi | Network name, or `None`. A name longer than 15 characters goes on its own line underneath. |

### Step 4: Validate

1.  **Battery-sense math:** The small voltage on the Batt line, and `Batt` in the Serial Monitor, should be about **2 × the junction voltage** you wrote down, within about 0.1 V. Over USB that is usually 4.7–5.0 V.
    *   The % reads 100, because 5 V is above a full cell's 4.2 V. That is expected with the stand-in.
2.  **Ultrasonic:** Aim the probe at a wall more than 25 cm away and move it. The distance should track a tape measure within a couple of centimeters. Inside 25 cm it should show "no echo" (the blind zone).
3.  **Rain gauge** (watch the Serial Monitor):
    *   Tip the bucket by hand 10 times. The count should go up by exactly 10.
    *   Tip it slowly and hold it halfway. It should still count only once per tip.
4.  **Display:** Dist and Batt refresh about once a second, the Batt line doesn't flash (D35 isn't wired yet), and WiFi reads None.

**Phase 01 is done when** all four checks pass.

---

## Phase 02: Home Network and ESP-NOW Link

This runs on USB power and doesn't need the ordered parts, so it can happen now. Only the CrowPanel joins Wi-Fi. The outdoor node never does. It sends its readings to the CrowPanel over ESP-NOW, a direct radio link.

### Step 1: Router Settings

1.  **2.4 GHz band:** Confirm the IoT network has one. ESP32 radios can't use 5 GHz. If the router uses one network name for both bands, that's fine.
2.  **Fixed channel:** Set the 2.4 GHz channel to **1, 6, or 11** instead of auto, and write the number down.
    *   While the CrowPanel is joined to Wi-Fi, its radio stays on the router's channel.
    *   ESP-NOW only works when the outdoor node transmits on that same channel.

### Step 2: Keep Credentials Out of GitHub

In each repo:
*   Create `include/secrets.h` and add it to `.gitignore`.
*   Commit a `secrets.example.h` with the same lines and placeholder values.

CrowPanel repo (`cistern-water-level-monitor-eink-display`):

```cpp
#pragma once
#define WIFI_SSID     "your-network-name"   // exactly as the router shows it
#define WIFI_PASSWORD "your-password"
```

Outdoor node repo (`cistern-water-level-monitor`):

```cpp
#pragma once
#define WIFI_SSID     "your-network-name"   // finds the channel and labels the OLED's WiFi line; the node never joins
#define WIFI_CHANNEL  6                     // the fixed channel from Step 1
#define CROWPANEL_MAC {0x00, 0x00, 0x00, 0x00, 0x00, 0x00}  // printed by the CrowPanel in Step 3
```

### Step 3: CrowPanel Joins Wi-Fi (Receiver Test)

Flash this test sketch to the CrowPanel. Keep the board and USB-serial settings already in your display repo's `platformio.ini`.

```cpp
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include "secrets.h"

// Arduino-ESP32 2.x signature. On core 3.x the first argument is
// const esp_now_recv_info_t *info, and the sender MAC is info->src_addr.
void onRecv(const uint8_t *mac, const uint8_t *data, int len) {
  Serial.printf("From %02X:%02X:%02X:%02X:%02X:%02X  %.*s\n",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], len, (const char *)data);
}

void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // Wi-Fi power saving can drop ESP-NOW packets
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) { delay(250); Serial.print("."); }
  Serial.printf("\nJoined %s on channel %d, IP %s\n",
                WIFI_SSID, WiFi.channel(), WiFi.localIP().toString().c_str());
  Serial.printf("CrowPanel MAC for the outdoor node: %s\n", WiFi.macAddress().c_str());

  if (esp_now_init() != ESP_OK) Serial.println("ESP-NOW init failed");
  esp_now_register_recv_cb(onRecv);
}

void loop() { delay(1000); }
```

Check the Serial Monitor:
*   The channel it prints must match the router setting from Step 1.
*   Copy the MAC address into the outdoor node's `secrets.h`. For example, `A0:B7:65:12:34:56` becomes `{0xA0, 0xB7, 0x65, 0x12, 0x34, 0x56}`.

### Step 4: Outdoor Node Sends Over ESP-NOW (Sender Test)

Save the Phase 01 `src/main.cpp` as `bench_main.txt` so it doesn't get compiled. Then flash this to the bench ESP32:

```cpp
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <ArduinoJson.h>
#include "secrets.h"

uint8_t crowPanelMac[] = CROWPANEL_MAC;
uint8_t channel = WIFI_CHANNEL;
volatile bool sendDone = false;
volatile bool sendOk = false;

// Arduino-ESP32 2.x signature (the official PlatformIO espressif32 platform).
void onSent(const uint8_t *mac, esp_now_send_status_t status) {
  sendOk = (status == ESP_NOW_SEND_SUCCESS);
  sendDone = true;
}

// Put the radio on the router's channel and register the CrowPanel as the peer.
void startEspNow(uint8_t ch) {
  esp_now_deinit();
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  esp_now_init();
  esp_now_register_send_cb(onSent);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, crowPanelMac, 6);
  peer.channel = ch;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
}

// Find the router's current channel without joining the network.
int findRouterChannel() {
  int n = WiFi.scanNetworks();
  int ch = -1;
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) == WIFI_SSID) { ch = WiFi.channel(i); break; }
  }
  WiFi.scanDelete();
  return ch;
}

bool sendJson(const char *buf, size_t len) {
  sendDone = false;
  if (esp_now_send(crowPanelMac, (const uint8_t *)buf, len) != ESP_OK) return false;
  unsigned long t0 = millis();
  while (!sendDone && millis() - t0 < 200) delay(1);  // wait for the CrowPanel's ACK
  return sendOk;
}

void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);  // radio on, but never connects to the router
  WiFi.disconnect();
  startEspNow(channel);
}

void loop() {
  static uint32_t seq = 0;
  StaticJsonDocument<200> doc;  // ESP-NOW payloads max out at 250 bytes
  doc["seq"] = seq;
  doc["uptime_s"] = millis() / 1000;
  char buf[200];
  size_t len = serializeJson(doc, buf, sizeof(buf));

  if (sendJson(buf, len)) {
    Serial.printf("Sent seq %lu on channel %d\n", (unsigned long)seq, channel);
  } else {
    int ch = findRouterChannel();
    if (ch > 0) channel = ch;
    startEspNow(channel);  // the scan moves the radio, so always reset the channel
    Serial.printf("Send failed. Router found on channel %d. Retrying.\n", ch);
  }
  seq++;
  delay(2000);
}
```

`sendJson()` returning true is the same signal the field firmware will use for the OLED's WiFi line: the CrowPanel heard the packet on the router's channel, so the readings are reaching the home network.

### Step 5: Validate

1.  **CrowPanel:** A packet arrives every 2 seconds and `seq` goes up by one each time.
2.  **Outdoor node:** It prints `Sent seq N on channel C` with no failures.
3.  **Channel recovery:**
    *   Change the router's channel, for example from 6 to 11, and wait for the CrowPanel to rejoin.
    *   The outdoor node should report a failed send, find the new channel and carry on.
    *   Set the router back afterward.
4.  **Link lost:** Unplug the CrowPanel. Every send should fail. That is the case where the OLED will read `WiFi None`.

### Step 6: Apple Home (HomeSpan on the CrowPanel)

This can wait until after Phase 05.

*   **Wi-Fi:** Add HomeSpan to the CrowPanel firmware. HomeSpan manages the Wi-Fi connection itself, using the same credentials.
*   **ESP-NOW:** Start it only after Wi-Fi is connected, and keep power saving off.
*   **Pairing:** Pair the CrowPanel in the Home app with its setup code.
*   **Open decisions:**
    *   HomeKit has no water-level or rainfall sensor type, so we need to decide how those readings appear in the Home app.
    *   HomeSpan works with Apple Home only. Google Home would need a different approach.

**Phase 02 is done when** the CrowPanel stays joined to Wi-Fi and receives the outdoor node's packets on the fixed channel.

---

## Phase 03: Field Power Stage and Solar Sense on the Bench

Do this when the cells, holder and U3V16F5 arrive. Check each item before it connects to anything else.

### Checks on Arrival

1.  **Cells:** Each 18650 reads within about 0.1 V of the other. Charge the lower one first if they differ.
2.  **Holder:** With both cells in, the leads read **≤ 4.2 V**. A reading of about 7–8 V means it is wired in series. Don't use it.
3.  **U3V16F5:** Solder on the loose header pins. It has no reverse-polarity protection, so double-check VIN and GND before applying power.

### Wire the Power Stage

1.  **Solar panel → TP4056:** If the panel came with a USB-C adapter, plug it into the TP4056's USB-C port for now. The plug only gets cut off in Phase 06, when the cable goes through its gland.
2.  **Panel voltage:** In full sun, with no cells connected yet, measure across the TP4056 input. It must read **≤ 6.0 V**, because the TP4056's absolute maximum is 6.5 V.
3.  **Cells → TP4056:** Holder leads → TP4056 **B+ / B−**.
4.  **TP4056 → boost:** **OUT+** → U3V16F5 **VIN**, and **OUT−** → U3V16F5 **GND**.
5.  **Boost output:** With nothing on the output, **VOUT** reads **4.8–5.2 V**.

### Run the Bench Circuit on Battery Power

1.  **Flash first:** While USB is still plugged in, set `SOLAR_SENSE_WIRED = true` in `src/main.cpp` and flash. Until D35 is wired in step 6, the Batt line may flash at random. Ignore it until then.
2.  **Unplug USB from the ESP32.** From here on, read the values on the OLED.
3.  **5 V source:** U3V16F5 **VOUT** → the breadboard 5V strip, and U3V16F5 GND → the GND strip. Leave the VIN jumper in place. The strip now feeds the ESP32 instead of the ESP32 feeding the strip.
4.  **Battery divider:** Move the top 100 kΩ from the 5V strip to **TP4056 B+**. The small voltage on the Batt line should match a multimeter reading at B+ within about 0.1 V, and the % should match the cell voltage (for example 3.87 V ≈ 60%).
5.  **Ground rule:** Load grounds go to **OUT−**, never to B−. B− and IN− connect only to the cells and the panel.
6.  **Solar sense (charging detection):** A second 100 kΩ / 100 kΩ divider halves the panel voltage for D35. It uses rows 21–29 on the left half of the breadboard, which are empty.
    1.  Solder a wire to the TP4056 **IN+** pad and push its other end into **21e**. The pad carries the panel voltage even while the panel is plugged into the USB-C port.
    2.  **R6 · 100 kΩ:** 21c → 25c.
    3.  **R7 · 100 kΩ:** 25d → 29d.
    4.  Short jumper from **29a** → the left − strip, row 29.
    5.  **Check before connecting:** In full sun, row 25 to GND reads half the panel voltage, about 2.5 V and **no more than 3.0 V**.
    6.  Then run a wire from **25e** → ESP32 **D35** (`L5`).
7.  **Charging:**
    *   In sun, the TP4056 charge LED lights and the Batt line on the OLED flashes.
    *   Cover the panel and the flashing stops within a second or two.
    *   When the cells reach about 4.15 V, the flashing stops even in sun. The TP4056 LED changes color a while later, once the cells are full.
8.  **Range check:**
    *   Flash the Phase 02 sender test.
    *   Carry the battery-powered setup to where the cistern box will go.
    *   Confirm the CrowPanel still receives every packet.
    *   Put the Phase 01 code back afterward, with `SOLAR_SENSE_WIRED = true`.

**Phase 03 is done when** the bench circuit runs from the cells with all Phase 01 checks still passing, and the Batt line flashes in sun and stops when the panel is covered.

---

## Phase 04: Solder the Junction Board

One EPLZON board (17 columns × rows A–J) replaces the breadboard. In each numbered column, holes A–E are connected and holes F–J are connected. Each of those 5-hole strips acts as a small rail.

### Before Soldering

*   Set the multimeter to continuity. Holes in the same column and half (e.g. 9A and 9D) beep. Holes in different halves (9A and 9J) don't.
*   Hold the board component side up, column 1 on the left, row J at the top. See `junction-board-layout.png`.
*   Wire colors: red = 5V, orange = 3V3, black = GND.

### Resistors and Jumper

Lay the resistors flat with their legs 4 holes apart.

| Part | Holes | Bands (1% metal film) |
|---|---|---|
| R1 · 1 kΩ | 1A – 5A | brown black black brown brown |
| R2a · 2.2 kΩ | 5B – 9B | red red black brown brown |
| R2b · 22 kΩ | 5C – 9C | red red black red brown |
| R3 · 10 kΩ | 13A – 17A | brown black black red brown |
| R4 · 100 kΩ | 1J – 5J | brown black black orange brown |
| R5 · 100 kΩ | 5I – 9I | brown black black orange brown |
| R6 · 100 kΩ | 13I – 17I | brown black black orange brown |
| R7 · 100 kΩ | 9J – 13J | brown black black orange brown |
| Jumper wire | 9E – 9F | joins the two GND strips |

R4 and R5 are the battery divider (B+ to D34). R6 and R7 are the solar-sense divider (panel to D35).

### Wires

| Strip | Hole | Wire to |
|---|---|---|
| 5V | 15F | U3V16F5 VOUT |
| 5V | 15G | ESP32 VIN terminal |
| 5V | 15H | JSN-SR04T VCC |
| 3V3 | 17C | ESP32 3V3 terminal |
| 3V3 | 17B | OLED VCC |
| GND | 9H | U3V16F5 GND |
| GND | 9G | ESP32 GND terminal (right block) |
| GND | 9D | JSN-SR04T GND |
| GND | 9A | Rain gauge wire A |
| B+ | 1H | TP4056 B+ (second wire on that pad) |
| Battery | 5G | ESP32 D34 terminal |
| Panel | 17J | TP4056 IN+ (second wire on that pad) |
| Solar | 13G | ESP32 D35 terminal |
| Echo in | 1C | JSN-SR04T Echo |
| Echo | 5D | ESP32 D18 terminal |
| Rain | 13E | Rain gauge wire B |
| Rain | 13D | ESP32 D27 terminal |

These go direct, not through the junction board:
*   JSN-SR04T Trig → D5 terminal
*   OLED SDA → D21 terminal, OLED SCL → D22 terminal, OLED GND → the ESP32 GND terminal on the left block (`L14`)
*   TP4056 OUT+ → U3V16F5 VIN, and TP4056 OUT− → U3V16F5 GND
*   Panel → TP4056 IN+/IN−
*   Holder → TP4056 B+/B−

TP4056 OUT− reaches the board through the U3V16F5 GND pad and the 9H wire, so system ground is still OUT−.

### After Soldering

1.  **No shorts:** With nothing connected, continuity between the 5V (15F), 3V3 (17C) and GND (9A) strips must **not** beep.
    *   Panel (17J) to GND and B+ (1H) to GND each read about 200 kΩ on the resistance setting. That is the dividers, not a short.
2.  **Wire it up:** Connect the board to the ESP32 terminals, the OLED and the power stage, with USB unplugged. Leave the D35 wire off for now.
3.  **Solar sense:** In full sun, 13G to GND reads **≤ 3.0 V**. Then connect the D35 wire.
4.  **Retest:** Repeat the Phase 01 checks and the Phase 03 charging check (Batt flashes in sun, stops when the panel is covered).

---

## Phase 05: Field Firmware (Done)

Implemented in `src/main.cpp` (Dec 2026), and current behavior is described in the README. Two changes from the list below:

- The gap from the sensor face to the full-water line (27.5 cm) and the report interval are now set on the CrowPanel admin page.
- No echo counts as full only within 10 cm of the full line.

The agreed behavior:

*   **Wake cycle:** Wake on a timer, take a median-of-5 distance reading and a battery reading, send them, then go back to deep sleep.
*   **Rain wake:** D27 (GPIO 27, an RTC pin) wakes the board on LOW (`ext0`).
    *   Add each tip to a counter kept in `RTC_DATA_ATTR` memory.
    *   Wait for the pin to return HIGH before sleeping again.
    *   Report the running total on the next timer wake.
*   **Transport:** JSON payload over ESP-NOW to the CrowPanel, based on the Phase 02 sender code. The node never joins Wi-Fi.
    *   It transmits on the router's fixed channel.
    *   After a failed send, it rescans for the channel and keeps it in `RTC_DATA_ATTR` memory so it survives deep sleep.
    *   Add `charging` (true/false) and `batt_pct` to the payload so the CrowPanel can show them too.
*   **Status display (OLED):**
    *   **When it shows:** For 60 seconds after the BOOT button (GPIO 0) is pressed, and for 60 seconds after first power-up. Timer and rain wakes leave it off.
    *   **BOOT wake:** GPIO 0 is an RTC pin. Enable it as an `ext1` wake source with `ESP_EXT1_WAKEUP_ALL_LOW`, alongside the rain gauge's `ext0`, and turn on its RTC pull-up.
    *   **Use BOOT, not EN.** EN resets the chip, which clears the rain tips counted since the last report and the saved channel. A BOOT wake keeps both. Don't hold BOOT while pressing EN, because that starts the firmware-upload mode.
    *   **While it shows:** Send one ESP-NOW report right away, so the WiFi line reflects the link as it is now. Take a new distance, battery and solar reading every 5 seconds, and redraw every 500 ms so the Batt value can flash. Keep counting rain tips.
    *   **Then:** Send the SSD1306 its display-off command (`SSD1306_DISPLAYOFF`) and deep-sleep. The display stays powered from 3V3 but draws only microamps while off.
    *   **Layout:** The same screen as Phase 01 (see the table in Phase 01, Step 3).
*   **Dist line:** Median-of-5 distance in cm, or `no echo`.
*   **Batt line:** Battery % from the 18650 resting-voltage table below, interpolated between points, with the voltage in small text.
    *   It is an estimate. It reads high while charging and low during a send.
    *   The battery divider is 100 kΩ / 100 kΩ with no filter capacitor, so single ADC readings are noisy (the bench showed ±10% swings). Read the battery and solar dividers first after waking, before the ultrasonic pings and the ESP-NOW send, using the trimmed-mean `readDividerVolts()` from the bench code. Keep a smoothed battery voltage in `RTC_DATA_ATTR` across wakes, so the reported % doesn't jump from one report to the next.

    | Volts | 3.00 | 3.45 | 3.68 | 3.74 | 3.77 | 3.79 | 3.82 | 3.87 | 3.92 | 3.98 | 4.06 | 4.20 |
    |---|---|---|---|---|---|---|---|---|---|---|---|---|
    | % | 0 | 5 | 10 | 20 | 30 | 40 | 50 | 60 | 70 | 80 | 90 | 100 |

    *   **Charging:** Panel voltage (D35 reading × 2) is at least **3.8 V** and above the battery voltage, and the battery is below **4.15 V**. (This was 4.5 V at first, but a charging TP4056 pulls the panel down to about 4.0 V.) While charging, the Batt value flashes about once a second.
*   **WiFi line:** The node never joins Wi-Fi, so this line reports the link that matters: whether the readings are reaching the home network.
    *   It shows `WIFI_SSID` from `secrets.h` when the CrowPanel acknowledged the last ESP-NOW packet. The CrowPanel only listens on the router's channel while it is joined to that network.
    *   It shows `None` when the send failed, even after a rescan for the channel.
*   **Calibration at install:**
    *   Set `SOUND_CM_PER_US` so a known tape-measured distance reads correctly.
    *   Confirm `MM_PER_TIP` with a measured pour of water through the gauge.
*   **Power check:** Measure deep-sleep current in series with the battery. Expect roughly 15–20 mA with this dev board (its regulator, power LED and the sensor's idle draw stay on). The OLED, switched off, and the solar-sense divider, which draws from the panel and not the cells, add almost nothing.

---

## Phase 06: Enclosure and Install

1.  **Glands:** Drill three 1/2" (12.5 mm) holes for PG7 glands: solar cable, ultrasonic probe cable, rain gauge cable. The OLED is inside the box and needs no gland.
2.  **Cables:**
    *   Pass each cable through its gland first: dome nut, then seal, then the gland body.
    *   Then cut the solar USB plug and solder the panel wires to TP4056 IN+/IN−. Check polarity with the multimeter first: normally red = +, black = −. Insulate any unused data wires.
    *   The 17J wire from the junction board shares the IN+ pad.
    *   The rain gauge's RJ11 plug is already off from Phase 01.
3.  **Mounting plate:** Mount the ESP32 adapter, junction board, TP4056, U3V16F5 and cell holder on the box's mounting plate.
    *   Place the ESP32 so its BOOT button is easy to reach with the lid open.
4.  **OLED:**
    *   Mount it facing the clear lid, where you can read it without opening the box.
    *   Keep it out of direct sun if the box faces south.
    *   Hold it with nylon standoffs or a dab of hot glue on the module's edges, never on the glass.
5.  **Ultrasonic probe:** Mount it at least 25 cm above the highest (overflow) water level, pointing straight down and clear of pipes and walls.
6.  **Seal:** Tighten the glands and seal them with silicone.
7.  **Calibrate:** Run the Phase 05 calibration. Press BOOT and check the OLED: distance matches the tape measure, Batt shows a sensible %, and WiFi shows the network name.
