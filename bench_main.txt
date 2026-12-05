#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// Pins (board labels in comments)
const int TRIG_PIN = 5;   // D5
const int ECHO_PIN = 18;  // D18, via 1k / (2.2k || 22k) divider
const int RAIN_PIN = 27;  // D27, 10k pull-up to 3V3
const int BATT_PIN = 34;  // D34, 100k / 100k divider (input-only pin)

const float MM_PER_TIP      = 0.3f;     // MISOL spec; calibrate with a measured pour
const float SOUND_CM_PER_US = 0.0343f;  // speed of sound at ~20 C; calibrate at install
const float BLIND_ZONE_CM   = 25.0f;    // JSN-SR04T can't measure closer than this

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

// ---- Battery -------------------------------------------------------------
// Average 16 calibrated ADC readings, then undo the 2:1 divider.
float readBatteryVolts() {
  uint32_t sumMv = 0;
  for (int i = 0; i < 16; i++) {
    sumMv += analogReadMilliVolts(BATT_PIN);
    delay(2);
  }
  return (sumMv / 16.0f) * 2.0f / 1000.0f;
}

// ---- Report ----------------------------------------------------------------
void report() {
  float dist = readDistanceCm();
  float batt = readBatteryVolts();
  uint32_t tips = rainTipCount;
  float rainMm = tips * MM_PER_TIP;

  if (dist < 0) Serial.printf("Dist: no echo | ");
  else          Serial.printf("Dist: %.1f cm | ", dist);
  Serial.printf("Batt: %.2f V | Rain: %.1f mm (%lu tips)\n", batt, rainMm, (unsigned long)tips);

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("BENCH DIAGNOSTIC");          // lines kept <= 21 chars (128 px)
  display.setCursor(0, 16);
  if (dist < 0) display.println("Dist: no echo");
  else          display.printf("Dist: %.1f cm\n", dist);
  display.setCursor(0, 32);
  display.printf("Batt: %.2f V\n", batt);
  display.setCursor(0, 48);
  display.printf("Rain: %.1f mm (%lu)\n", rainMm, (unsigned long)tips);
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
  } else {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.println("Cistern Node Bench");
    display.display();
  }
}

void loop() {
  serviceRainGauge();

  static unsigned long lastReport = 0;
  if (millis() - lastReport >= 1000) {
    lastReport = millis();
    report();
  }
  delay(5);
}
