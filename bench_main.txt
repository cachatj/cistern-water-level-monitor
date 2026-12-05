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
