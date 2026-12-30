// Cistern outdoor node: field firmware (Phase 05).
//
// Sleeps most of the time. Wakes on:
//   * timer (every 15 min, or as set on the admin page): read battery, solar, tank level, send to the CrowPanel over ESP-NOW
//   * rain gauge tip (D27 LOW, ext0): count it, go straight back to sleep
//   * BOOT button (GPIO 0 LOW, ext1) or power-up: show the OLED status screen for 60 s, then sleep
// After each report the CrowPanel replies with settings from its admin page
// (sensor gap, report interval) and, when one is queued, a firmware update.
// Updates arrive over ESP-NOW too, so the node never joins Wi-Fi. The bench
// sketch lives in bench_main.txt.

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <esp_sleep.h>
#include <driver/rtc_io.h>
#include <sys/time.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include "node_ota.h"
#include "secrets.h"

// ---- Pins (board labels in comments) --------------------------------------
const int TRIG_PIN  = 5;   // D5
const int ECHO_PIN  = 18;  // D18, via 1k / (2.2k || 22k) divider
const int RAIN_PIN  = 27;  // D27, 10k pull-up to 3V3, RTC pin (ext0 wake)
const int BATT_PIN  = 34;  // D34, 100k / 100k divider from B+ (input-only pin)
const int SOLAR_PIN = 35;  // D35, 100k / 100k divider from TP4056 IN+ (input-only pin)
const int BOOT_PIN  = 0;   // BOOT button, RTC pin (ext1 wake)

// ---- Tank geometry ------------------------------------------------------------
// Water is FULL_DEPTH_CM deep when the tank is full. The sensor face sits
// gapCm() above that full-water line: about 25-30 cm at this install. The gap
// is set on the CrowPanel admin page; DEFAULT_GAP_CM applies until it arrives.
const float FULL_DEPTH_CM  = 134.0f;  // 53 in, bottom to full-water line
const float DEFAULT_GAP_CM = 27.5f;

// The JSN-SR04T can't see closer than this. Set to 23.5 cm (safely below the
// 27.5 cm full-water gap) to reject 20-23 cm cold-weather transducer ringdown.
const float BLIND_ZONE_CM = 23.5f;

const float MM_PER_TIP      = 0.3f;     // MISOL spec; calibrate with a measured pour
const float SOUND_CM_PER_US = 0.0343f;  // speed of sound at ~20 C; calibrate at install

// ---- Timing -----------------------------------------------------------------
const uint16_t DEFAULT_INTERVAL_MIN = 20;
const int      PING_COUNT           = 9;    // pings per read (after 1 warm-up ping)
const uint32_t PING_SPACING_MS      = 200;  // let concrete-box reverberation decay
const float    CLUSTER_GAP_CM       = 5.0f; // max gap between pings in one cluster
const uint32_t REPLY_WAIT_MS        = 300;  // CrowPanel replies right after its ACK
const uint32_t DISPLAY_ON_MS       = 60000;
const uint32_t DISPLAY_READ_MS     = 5000;
const uint32_t DISPLAY_BLINK_MS    = 500;

// ---- Charging detection -----------------------------------------------------
// While the TP4056 charges, it loads the panel down to just above the battery
// voltage (e.g. 4.03 V panel / 3.93 V battery in sun), so a fixed 4.5 V cutoff
// misses real charging. A dark panel reads ~0.3 V.
const float PANEL_ON_V     = 3.8f;   // panel producing at all
const float PANEL_ABOVE_V  = 0.05f;  // and above the battery, so current can flow
const float BATT_FULL_V    = 4.15f;  // cells close to full

// ---- State kept across deep sleep -------------------------------------------
// RTC memory survives deep sleep but is cleared by power-up and by EN.
RTC_DATA_ATTR uint8_t  rtcChannel      = WIFI_CHANNEL;
RTC_DATA_ATTR uint32_t rtcSeq          = 0;
RTC_DATA_ATTR volatile uint32_t rtcTipsPending = 0;  // tips not yet acked by the CrowPanel (ISR writes it)
RTC_DATA_ATTR float    rtcBattSmoothV  = 0.0f;  // smoothed battery voltage
RTC_DATA_ATTR float    rtcLastGoodCm   = -1.0f; // last real echo, for the no-echo rule
RTC_DATA_ATTR bool     rtcLevelFull    = false; // last report was full
RTC_DATA_ATTR bool     rtcLinkOk       = false; // CrowPanel acked the last packet
RTC_DATA_ATTR int64_t  rtcNextReportUs = 0;     // when the next timer report is due
// Settings from the CrowPanel (also saved in NVS so they survive power loss)
RTC_DATA_ATTR bool     rtcCfgLoaded    = false;
RTC_DATA_ATTR float    rtcGapCm        = DEFAULT_GAP_CM;
RTC_DATA_ATTR uint16_t rtcIntervalMin  = DEFAULT_INTERVAL_MIN;
RTC_DATA_ATTR uint32_t rtcCfgVer       = 0;
RTC_DATA_ATTR char     rtcFw[9]        = "";    // first 8 chars of this firmware's md5
RTC_DATA_ATTR char     rtcOtaResult[24] = "";   // last update failure, sent once

float gapCm()            { return rtcGapCm; }
float sensorToBottomCm() { return FULL_DEPTH_CM + rtcGapCm; }
// No echo counts as full only if the last good reading was within 10 cm of
// the full line, i.e. the water was right at the top.
float nearFullCm()       { return rtcGapCm + 10.0f; }
// Anything farther than the tank bottom plus a margin is a stray echo.
float maxValidCm()       { return sensorToBottomCm() + 30.0f; }
int64_t intervalUs()     { return (int64_t)rtcIntervalMin * 60 * 1000000LL; }

// ---- Readings ---------------------------------------------------------------
enum LevelState { LEVEL_OK, LEVEL_FULL, LEVEL_ERROR };

struct Readings {
  float distCm = -1.0f;     // selected echo distance, -1 when none
  float distMinCm = -1.0f;  // shortest valid ping in this wake
  float distMaxCm = -1.0f;  // farthest valid ping in this wake
  int pingsGood = 0;        // count of valid pings (0..PING_COUNT)
  LevelState level = LEVEL_ERROR;
  int levelPct = -1;        // 0-100, -1 on error
  float battV = 0.0f;       // smoothed
  float solarV = 0.0f;
  bool charging = false;
};
Readings rd;

Adafruit_SSD1306 display(128, 64, &Wire, -1);
uint8_t crowPanelMac[] = CROWPANEL_MAC;

// Microseconds since first power-up. The RTC keeps this running through deep sleep.
int64_t nowUs() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return (int64_t)tv.tv_sec * 1000000LL + tv.tv_usec;
}

// ---- Rain gauge ---------------------------------------------------------------
// One tip per switch closure. The switch stays closed for a few hundred ms and
// bounces on release, so the counter re-arms only after 50 ms of HIGH.
volatile bool rainArmed = true;
bool waitingForRelease = false;
unsigned long releaseStart = 0;

void IRAM_ATTR handleRainTip() {
  if (rainArmed) {
    rtcTipsPending++;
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

// Wait until the switch has been open for 50 ms. Returns false if it's still
// closed after timeoutMs (bucket resting on the reed switch).
bool waitForRainRelease(uint32_t timeoutMs) {
  unsigned long t0 = millis(), highSince = 0;
  bool high = false;
  while (millis() - t0 < timeoutMs) {
    if (digitalRead(RAIN_PIN) == HIGH) {
      if (!high) { high = true; highSince = millis(); }
      else if (millis() - highSince >= 50) return true;
    } else {
      high = false;
    }
    delay(2);
  }
  return false;
}

// ---- Battery and solar ----------------------------------------------------------
// 32 calibrated ADC readings, drop the 8 lowest and 8 highest, average the
// middle 16, undo the 2:1 divider. The first conversion after a pin switch is
// discarded because it can carry charge from the previous pin.
float readDividerVolts(int pin) {
  const int N = 32, TRIM = 8;
  uint32_t mv[N];
  analogReadMilliVolts(pin);
  for (int i = 0; i < N; i++) {
    mv[i] = analogReadMilliVolts(pin);
    delayMicroseconds(500);
  }
  for (int i = 1; i < N; i++) {
    uint32_t k = mv[i];
    int j = i - 1;
    while (j >= 0 && mv[j] > k) { mv[j + 1] = mv[j]; j--; }
    mv[j + 1] = k;
  }
  uint32_t sum = 0;
  for (int i = TRIM; i < N - TRIM; i++) sum += mv[i];
  return (sum / float(N - 2 * TRIM)) * 2.0f / 1000.0f;
}

// 18650 resting voltage -> approximate charge left.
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

// Read the dividers first, while the radio and the ultrasonic sensor are idle.
// alpha sets how fast the smoothed battery voltage follows a new reading.
void readPower(float alpha) {
  float v = readDividerVolts(BATT_PIN);
  rtcBattSmoothV = (rtcBattSmoothV <= 0.0f) ? v : rtcBattSmoothV + alpha * (v - rtcBattSmoothV);
  rd.battV = rtcBattSmoothV;
  rd.solarV = readDividerVolts(SOLAR_PIN);
  rd.charging = rd.solarV >= PANEL_ON_V && rd.solarV > rd.battV + PANEL_ABOVE_V && rd.battV < BATT_FULL_V;
}

// ---- Ultrasonic and tank level ------------------------------------------------------
enum Ping { PING_OK, PING_TOO_CLOSE, PING_NONE };

Ping pingOnce(float &cm) {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(5);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(20);                                // JSN-SR04T needs a 20 us trigger
  digitalWrite(TRIG_PIN, LOW);
  unsigned long us = pulseIn(ECHO_PIN, HIGH, 60000UL);
  if (us == 0) return PING_NONE;
  cm = us * SOUND_CM_PER_US / 2.0f;
  if (cm < BLIND_ZONE_CM) return PING_TOO_CLOSE;
  if (cm > maxValidCm()) return PING_NONE;
  return PING_OK;
}

int levelPercentFromDistance(float cm) {
  float waterCm = sensorToBottomCm() - cm;
  int pct = (int)lroundf(waterCm / FULL_DEPTH_CM * 100.0f);
  return constrain(pct, 0, 100);
}

// 1 warm-up ping (discarded) + PING_COUNT pings spaced PING_SPACING_MS apart
// so acoustic reverberation inside the concrete box decays between pings.
// Prefers the farthest consistent cluster (>= 2 pings within CLUSTER_GAP_CM)
// so closer wall/collar echoes don't mask a deeper water surface.
void readLevel() {
  float dummy;
  pingOnce(dummy);  // warm-up ping, discarded
  delay(PING_SPACING_MS);

  float good[PING_COUNT];
  int nGood = 0, nClose = 0;
  for (int i = 0; i < PING_COUNT; i++) {
    float cm;
    Ping p = pingOnce(cm);
    if (p == PING_OK) good[nGood++] = cm;
    else if (p == PING_TOO_CLOSE) nClose++;
    if (i + 1 < PING_COUNT) delay(PING_SPACING_MS);
  }

  rd.distMinCm = -1.0f;
  rd.distMaxCm = -1.0f;
  rd.pingsGood = nGood;

  if (nGood > 0 && nGood >= nClose) {
    for (int i = 1; i < nGood; i++) {
      float k = good[i];
      int j = i - 1;
      while (j >= 0 && good[j] > k) { good[j + 1] = good[j]; j--; }
      good[j + 1] = k;
    }
    rd.distMinCm = good[0];
    rd.distMaxCm = good[nGood - 1];

    // Pick the median of the farthest cluster with >= 2 pings; fallback to overall median.
    float selected = good[nGood / 2];
    int end = nGood - 1;
    while (end >= 0) {
      int start = end;
      while (start > 0 && (good[start] - good[start - 1]) <= CLUSTER_GAP_CM) start--;
      int len = end - start + 1;
      if (len >= 2) {
        selected = good[start + len / 2];
        break;
      }
      end = start - 1;
    }

    rd.distCm = selected;
    rd.level = LEVEL_OK;
    rd.levelPct = levelPercentFromDistance(rd.distCm);
    rtcLastGoodCm = rd.distCm;
    rtcLevelFull = (rd.levelPct >= 100);
    return;
  }

  rd.distCm = -1.0f;
  bool wasNearFull = rtcLevelFull || (rtcLastGoodCm > 0.0f && rtcLastGoodCm <= nearFullCm());
  bool bootNearFull = (rtcLastGoodCm < 0.0f && nClose >= 3);
  if ((nClose > 0 && (wasNearFull || bootNearFull)) || (nClose == 0 && wasNearFull)) {
    // Water is in the blind zone and history confirms it was near full.
    rd.level = LEVEL_FULL;
    rd.levelPct = 100;
    rtcLevelFull = true;
  } else {
    // No echo or sudden close glitch when tank wasn't near full: sensor/condensation fault.
    rd.level = LEVEL_ERROR;
    rd.levelPct = -1;
  }
}

void takeReadings(float battAlpha) {
  readPower(battAlpha);
  readLevel();
  Serial.printf("Level: %s %d%% (%.1f cm, pings %d/%d [%.1f..%.1f]) | Batt: %.3f V (%d%%) | Solar: %.2f V%s | Rain pending: %lu tips\n",
                rd.level == LEVEL_OK ? "ok" : rd.level == LEVEL_FULL ? "full" : "error",
                rd.levelPct, rd.distCm, rd.pingsGood, PING_COUNT, rd.distMinCm, rd.distMaxCm,
                rd.battV, batteryPercent(rd.battV), rd.solarV,
                rd.charging ? " charging" : "", (unsigned long)rtcTipsPending);
}

// ---- ESP-NOW ----------------------------------------------------------------
volatile bool sendDone = false;
volatile bool sendOk = false;

// Arduino-ESP32 2.x signature (the official PlatformIO espressif32 platform).
void onSent(const uint8_t *mac, esp_now_send_status_t status) {
  sendOk = (status == ESP_NOW_SEND_SUCCESS);
  sendDone = true;
}

// The CrowPanel's reply: {"cv":N,"gap":27.5,"int":15[,"cmd":"update","size":N,"md5":...]}
// Firmware chunks ('C') and aborts ('E') go to the OTA code.
char replyBuf[251];
volatile bool replyReady = false;

void onRecv(const uint8_t *mac, const uint8_t *data, int len) {
  if (len <= 0 || len > 250 || memcmp(mac, crowPanelMac, 6) != 0) return;
  if (data[0] == 'C' || data[0] == 'E') { otaHandleRecv(data, len); return; }
  if (replyReady || data[0] != '{') return;
  memcpy(replyBuf, data, len);
  replyBuf[len] = '\0';
  replyReady = true;
}

void startEspNow(uint8_t ch) {
  esp_now_deinit();
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  esp_now_init();
  esp_now_register_send_cb(onSent);
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, crowPanelMac, 6);
  peer.channel = ch;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
}

bool sendBuffer(const char *buf, size_t len) {
  sendDone = false;
  if (esp_now_send(crowPanelMac, (const uint8_t *)buf, len) != ESP_OK) return false;
  unsigned long t0 = millis();
  while (!sendDone && millis() - t0 < 200) delay(1);  // wait for the CrowPanel's ACK
  return sendDone && sendOk;
}

// ---- Settings and updates from the CrowPanel ---------------------------------------
void loadConfig() {
  if (rtcCfgLoaded) return;
  Preferences p;
  p.begin("node", true);
  rtcGapCm = p.getFloat("gap", DEFAULT_GAP_CM);
  rtcIntervalMin = p.getUShort("int", DEFAULT_INTERVAL_MIN);
  rtcCfgVer = p.getUInt("cv", 0);
  p.end();
  strlcpy(rtcFw, ESP.getSketchMD5().substring(0, 8).c_str(), sizeof(rtcFw));
  rtcCfgLoaded = true;
  Serial.printf("Config v%lu: gap %.1f cm, every %u min, fw %s (built %s %s)\n",
                (unsigned long)rtcCfgVer, rtcGapCm, rtcIntervalMin, rtcFw, __DATE__, __TIME__);
}

void showOledMessage(const char *line1, const char *line2);
bool oledActive = false;

// Apply the CrowPanel's reply. Returns the firmware size when an update is
// wanted (0 otherwise), with its md5 in md5Out.
uint32_t applyReply(String &md5Out) {
  StaticJsonDocument<384> doc;
  if (deserializeJson(doc, replyBuf)) return 0;
  uint32_t cv = doc["cv"] | 0;
  if (cv && cv != rtcCfgVer) {
    float gap = doc["gap"] | rtcGapCm;
    int interval = doc["int"] | (int)rtcIntervalMin;
    if (gap >= 0 && gap <= 80 && interval >= 1 && interval <= 240) {
      rtcGapCm = gap;
      rtcIntervalMin = interval;
      rtcCfgVer = cv;
      Preferences p;
      p.begin("node", false);
      p.putFloat("gap", rtcGapCm);
      p.putUShort("int", rtcIntervalMin);
      p.putUInt("cv", rtcCfgVer);
      p.end();
      Serial.printf("New config v%lu: gap %.1f cm, every %u min\n", (unsigned long)cv, gap, interval);
    }
  }
  // The CrowPanel's exact channel. A neighbouring channel can still get through
  // (they overlap), but more weakly, so move to the exact one for the next report.
  uint8_t ch = doc["ch"] | 0;
  if (ch >= 1 && ch <= 13 && ch != rtcChannel) {
    Serial.printf("CrowPanel is on channel %u, moving from %u\n", ch, rtcChannel);
    rtcChannel = ch;
  }
  const char *cmd = doc["cmd"] | "";
  const char *md5 = doc["md5"] | "";
  uint32_t size = doc["size"] | 0;
  if (strcmp(cmd, "update") == 0 && size > 0 && strlen(md5) == 32 && !ESP.getSketchMD5().equalsIgnoreCase(md5)) {
    md5Out = md5;
    return size;
  }
  return 0;
}

void otaProgress(int pct) {
  if (!oledActive) return;
  char line[12];
  snprintf(line, sizeof(line), "%d%%", pct);
  showOledMessage("Updating", line);
}

// Send the current readings. On failure, rescan for the router's channel once
// and retry. Rain tips are cleared only after the CrowPanel acks them.
void sendReport() {
  uint32_t tips = rtcTipsPending;

  StaticJsonDocument<384> doc;  // ESP-NOW payloads max out at 250 bytes
  doc["seq"] = rtcSeq;
  // serialized() keeps floats at fixed decimals (0.28, not 0.280000001).
  doc["distance"] = rd.distCm < 0 ? serialized(String("-1")) : serialized(String(rd.distCm, 1));
  if (rd.pingsGood > 0) {
    doc["d_min"] = serialized(String(rd.distMinCm, 1));
    doc["d_max"] = serialized(String(rd.distMaxCm, 1));
  }
  doc["n_good"] = rd.pingsGood;
  doc["level_pct"] = rd.levelPct;
  doc["level"] = rd.level == LEVEL_OK ? "ok" : rd.level == LEVEL_FULL ? "full" : "error";
  doc["battery"] = batteryPercent(rd.battV);
  doc["batt_v"] = serialized(String(rd.battV, 2));
  doc["charging"] = rd.charging;
  doc["solar_v"] = serialized(String(rd.solarV, 2));
  doc["rain"] = tips;  // tips since the last acknowledged report
  doc["fw"] = rtcFw;
  doc["cv"] = rtcCfgVer;
  if (rtcOtaResult[0]) doc["ota"] = rtcOtaResult;
  char buf[250];
  size_t len = serializeJson(doc, buf, sizeof(buf));

  WiFi.mode(WIFI_STA);  // radio on, but never connects to the router
  WiFi.disconnect();
  replyReady = false;
  startEspNow(rtcChannel);
  bool ok = sendBuffer(buf, len);
  if (!ok) {
    // The CrowPanel follows its router's channel, which can change (new network,
    // another access point). Try each channel until it ACKs, and remember it.
    for (uint8_t ch = 1; ch <= 13 && !ok; ch++) {
      if (ch == rtcChannel) continue;
      startEspNow(ch);
      ok = sendBuffer(buf, len);
      if (ok) {
        Serial.printf("CrowPanel found on channel %u (was %u)\n", ch, rtcChannel);
        rtcChannel = ch;
      }
    }
    if (!ok) startEspNow(rtcChannel);
  }
  if (ok) {
    unsigned long t0 = millis();
    while (!replyReady && millis() - t0 < REPLY_WAIT_MS) delay(2);
  }

  rtcLinkOk = ok;
  if (ok) {
    rtcTipsPending -= tips;  // keep tips that arrived during the send
    rtcOtaResult[0] = '\0';  // delivered
  }
  rtcSeq++;
  Serial.printf("Sent %s on channel %u: %s\n", ok ? "OK" : "FAILED", rtcChannel, buf);

  if (replyReady) {
    Serial.printf("Reply: %s\n", replyBuf);
    String md5;
    uint32_t size = applyReply(md5);
    if (size) {
      // Still on the panel's channel with ESP-NOW running: pull the image now.
      if (oledActive) showOledMessage("Updating", "0%");
      String err = runEspNowUpdate(crowPanelMac, size, md5.c_str(), otaProgress);  // restarts on success
      strlcpy(rtcOtaResult, err.c_str(), sizeof(rtcOtaResult));
      Serial.printf("OTA failed: %s\n", err.c_str());
      if (oledActive) showOledMessage("Update", "failed");
    }
  }
  esp_now_deinit();
  WiFi.mode(WIFI_OFF);
}

// ---- Status display -----------------------------------------------------------
void showOledMessage(const char *line1, const char *line2) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(0, 8);  display.print(line1);
  display.setCursor(0, 32); display.print(line2);
  display.display();
}

// 128 x 64 px. Size-1 text is 6 x 8 px per character, size 2 is 12 x 16.
void drawStatus(bool blinkOn) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  display.setTextSize(1); display.setCursor(0, 4); display.print("Tank");
  display.setTextSize(2); display.setCursor(34, 0);
  if (rd.level == LEVEL_ERROR) {
    display.print("no echo");
  } else {
    display.printf("%d%%", rd.levelPct);
    display.setTextSize(1); display.setCursor(94, 4);
    if (rd.level == LEVEL_FULL) display.print("full");
    else                        display.printf("%.0fcm", rd.distCm);
  }

  display.setTextSize(1); display.setCursor(0, 26); display.print("Batt");
  if (!rd.charging || blinkOn) {                       // the value flashes while charging
    display.setTextSize(2); display.setCursor(34, 22);
    display.printf("%d%%", batteryPercent(rd.battV));
    display.setTextSize(1); display.setCursor(94, 26);
    display.printf("%.2fV", rd.battV);
  }

  display.setTextSize(1); display.setCursor(0, 44); display.print("Link");
  display.setCursor(34, 44);
  if (rtcLinkOk) display.printf("OK ch %u", rtcChannel);  // the CrowPanel ACKed the last report
  else           display.print("None");

  display.display();
}

// 60 seconds of status screen. One report right away so the WiFi line is
// current, new readings every 5 s, redraw every 500 ms so Batt can flash.
void runDisplaySession() {
  Wire.begin(21, 22);  // D21 = SDA, D22 = SCL
  bool oled = display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  if (!oled) Serial.println("SSD1306 not found at 0x3C - check wiring");
  if (oled) display.ssd1306_command(SSD1306_DISPLAYON);
  oledActive = oled;

  takeReadings(1.0f);  // a fresh battery reading, not blended with the last one
  sendReport();
  rtcNextReportUs = nowUs() + intervalUs();

  unsigned long start = millis(), lastRead = millis(), lastBlink = 0;
  bool blinkOn = true;
  while (millis() - start < DISPLAY_ON_MS) {
    serviceRainGauge();
    if (millis() - lastRead >= DISPLAY_READ_MS) {
      lastRead = millis();
      takeReadings(0.2f);
    }
    if (oled && millis() - lastBlink >= DISPLAY_BLINK_MS) {
      lastBlink = millis();
      blinkOn = !blinkOn;
      drawStatus(blinkOn);
    }
    delay(5);
  }

  if (oled) {
    display.clearDisplay();
    display.display();
    display.ssd1306_command(SSD1306_DISPLAYOFF);  // stays powered, draws microamps
  }
}

// ---- Deep sleep -----------------------------------------------------------------
void goToSleep() {
  int64_t waitUs = rtcNextReportUs - nowUs();
  if (waitUs < 1000000LL) waitUs = 1000000LL;
  esp_sleep_enable_timer_wakeup((uint64_t)waitUs);

  // Rain: wake on LOW. If the switch is stuck closed, skip it this time, or it
  // would wake the board over and over. The next timer wake checks again.
  if (waitForRainRelease(2000)) {
    esp_sleep_enable_ext0_wakeup((gpio_num_t)RAIN_PIN, 0);
  } else {
    Serial.println("Rain switch stuck closed; rain wake off until next report");
  }

  // BOOT button: wake on LOW, with the RTC pull-up holding it HIGH meanwhile.
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
  rtc_gpio_pullup_en((gpio_num_t)BOOT_PIN);
  rtc_gpio_pulldown_dis((gpio_num_t)BOOT_PIN);
  esp_sleep_enable_ext1_wakeup(1ULL << BOOT_PIN, ESP_EXT1_WAKEUP_ALL_LOW);

  Serial.printf("Sleeping %lld s\n", waitUs / 1000000LL);
  Serial.flush();
  esp_deep_sleep_start();
}

// ---- Main -------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  // Return the wake pins from the RTC domain to normal GPIO use.
  rtc_gpio_deinit((gpio_num_t)RAIN_PIN);
  rtc_gpio_deinit((gpio_num_t)BOOT_PIN);

  pinMode(TRIG_PIN, OUTPUT);
  digitalWrite(TRIG_PIN, LOW);
  pinMode(ECHO_PIN, INPUT);
  pinMode(RAIN_PIN, INPUT_PULLUP);  // external 10k does the real work
  pinMode(BOOT_PIN, INPUT_PULLUP);

  if (cause == ESP_SLEEP_WAKEUP_EXT0) {
    // Rain tip: count it and go straight back to sleep. No readings, no radio.
    rtcTipsPending++;
    goToSleep();
  }

  attachInterrupt(digitalPinToInterrupt(RAIN_PIN), handleRainTip, FALLING);
  loadConfig();  // NVS read on power-up only; RTC keeps it across sleeps

  if (cause == ESP_SLEEP_WAKEUP_TIMER) {
    takeReadings(0.3f);
    sendReport();
    rtcNextReportUs = nowUs() + intervalUs();
  } else {
    // BOOT button, power-up or EN: show the status screen.
    Serial.println(cause == ESP_SLEEP_WAKEUP_EXT1 ? "BOOT wake" : "Power-up");
    // Wait for BOOT to be released so it doesn't wake the board again.
    unsigned long t0 = millis();
    while (digitalRead(BOOT_PIN) == LOW && millis() - t0 < 5000) delay(10);
    runDisplaySession();
  }

  detachInterrupt(digitalPinToInterrupt(RAIN_PIN));
  goToSleep();
}

void loop() {}  // never reached: setup() always ends in deep sleep
