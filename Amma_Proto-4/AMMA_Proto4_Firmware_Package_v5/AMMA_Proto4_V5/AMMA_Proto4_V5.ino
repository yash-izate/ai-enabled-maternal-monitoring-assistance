/*
  AMMA Proto 4 - V5 Improved
  ESP32-S3 + ADS1115 + MPU6050 + SSD1306 OLED

  Channel 1:
    field1 = Left piezo raw ADC
    field2 = Right piezo raw ADC
    field3 = Acceleration X
    field4 = Acceleration Y
    field5 = Acceleration Z
    field6 = Gyroscope X
    field7 = Gyroscope Y
    field8 = Gyroscope Z

  Channel 2:
    field1 = Activity code
    field2 = Maternal motion flag
    field3 = Left event flag
    field4 = Right event flag
    field5 = Combined event flag
    field6 = Combined event count

  IMPORTANT:
  - Replace credentials with your own locally.
  - Rotate previously exposed Wi-Fi and ThingSpeak credentials.
  - TLS certificate verification is disabled in this prototype.
  - Event thresholds are experimental.
  - This firmware does not confirm fetal kicks.
  - HTTPS uploads remain synchronous and can interrupt sampling.
*/

#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_ADS1X15.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "activity_classifier.h"

// ---------------- USER CONFIGURATION ----------------

static const char WIFI_SSID[] = "Moto101";
static const char WIFI_PASSWORD[] = "223334444";

static const char TS_WRITE_KEY_CH1[] =
    "ZDEJVDDDIPH8IVH4";

static const char TS_WRITE_KEY_CH2[] =
    "9N652OLQA3BP1KE1";

static const unsigned long TS_CHANNEL_ID_CH1 = 3465279;
static const unsigned long TS_CHANNEL_ID_CH2 = 3604886;

// --------------------------------------------------

namespace cfg {

constexpr int SDA_PIN = 8;
constexpr int SCL_PIN = 9;

constexpr uint8_t OLED_ADDR = 0x3C;
constexpr uint8_t ADS_ADDR = 0x48;
constexpr uint8_t MPU_ADDR = 0x68;

constexpr uint32_t I2C_HZ = 400000;

constexpr uint32_t SAMPLE_PERIOD_US = 10000;
constexpr uint32_t SERIAL_PERIOD_MS = 100;
constexpr uint32_t OLED_PERIOD_MS = 250;

constexpr uint32_t WIFI_RETRY_MS = 10000;
constexpr uint32_t TS_INTERVAL_MS = 20000;

// Piezo detector parameters.
// Tune only using marked and controlled test recordings.

constexpr float EVENT_THRESHOLD_COUNTS = 2500.0f;
constexpr float BASELINE_ALPHA = 0.01f;

constexpr uint16_t EVENT_CONFIRM_SAMPLES = 2;
constexpr uint32_t EVENT_REFRACTORY_MS = 500;
constexpr uint32_t EVENT_WINDOW_MS = 250;

}  // namespace cfg

Adafruit_SSD1306 oled(128, 64, &Wire, -1);
Adafruit_ADS1115 ads;
Adafruit_MPU6050 imu;

WiFiClientSecure secureClient;
HTTPClient http;

act::Classifier classifier;

// ---------------- DATA STRUCTURES ----------------

struct SensorFrame {
  uint32_t t_ms = 0;

  int16_t piezoL = 0;
  int16_t piezoR = 0;

  float ax = 0.0f;
  float ay = 0.0f;
  float az = 0.0f;

  float gx = 0.0f;
  float gy = 0.0f;
  float gz = 0.0f;
};

struct EventDetector {
  float baseline = 0.0f;
  float residualPeak = 0.0f;

  uint16_t aboveCount = 0;

  uint32_t eventStartMs = 0;
  uint32_t lastEventMs = 0;

  bool initialized = false;
  bool active = false;
  bool eventFlag = false;

  uint32_t eventCount = 0;

  void update(int16_t raw, uint32_t nowMs) {
    eventFlag = false;

    if (!initialized) {
      baseline = raw;
      initialized = true;
      return;
    }

    const float residual =
        static_cast<float>(raw) - baseline;

    const float magnitude = fabsf(residual);

    if (!active) {
      // Slow baseline tracking.
      // Do not update baseline excessively during a transient.
      if (magnitude < cfg::EVENT_THRESHOLD_COUNTS) {
        baseline +=
            cfg::BASELINE_ALPHA *
            (static_cast<float>(raw) - baseline);
      }

      if (magnitude >= cfg::EVENT_THRESHOLD_COUNTS) {
        if (aboveCount == 0) {
          eventStartMs = nowMs;
          residualPeak = magnitude;
        } else if (magnitude > residualPeak) {
          residualPeak = magnitude;
        }

        if (aboveCount < 65535) {
          ++aboveCount;
        }

        if (aboveCount >= cfg::EVENT_CONFIRM_SAMPLES &&
            (nowMs - lastEventMs >=
             cfg::EVENT_REFRACTORY_MS)) {

          active = true;
          eventFlag = true;

          ++eventCount;
          lastEventMs = nowMs;
        }
      } else {
        aboveCount = 0;
        residualPeak = 0.0f;
      }
    } else {
      if (magnitude > residualPeak) {
        residualPeak = magnitude;
      }

      if (nowMs - eventStartMs >= cfg::EVENT_WINDOW_MS) {
        active = false;
        aboveCount = 0;
        residualPeak = 0.0f;
      }
    }
  }
};

// ---------------- GLOBAL STATE ----------------

SensorFrame frame;

EventDetector leftDetector;
EventDetector rightDetector;

bool wifiOK = false;
bool ch1OK = false;
bool ch2OK = false;

long ch1Entry = 0;
long ch2Entry = 0;

uint32_t lastWifiAttemptMs = 0;
uint32_t lastCh1Ms = 0;
uint32_t lastCh2Ms = 0;

uint32_t lastSerialMs = 0;
uint32_t lastOledMs = 0;

uint32_t combinedEventCount = 0;
uint32_t lastCombinedEventMs = 0;

bool maternalMotionFlag = false;

bool leftEventThisInterval = false;
bool rightEventThisInterval = false;
bool combinedEventThisInterval = false;

uint8_t currentActivityCode = 0;

uint32_t sampleCount = 0;
uint32_t missedSampleSlots = 0;

uint32_t nextSampleUs = 0;

// ---------------- ACTIVITY HELPERS ----------------

static const char* activityLabel() {
  return act::label(classifier.activity());
}

static uint8_t activityCode() {
  switch (classifier.activity()) {
    case act::Activity::Sitting:
      return 1;

    case act::Activity::Standing:
      return 2;

    case act::Activity::Walking:
      return 3;

    case act::Activity::Lying:
      return 4;

    case act::Activity::SitStand:
      return 5;

    case act::Activity::Moving:
      return 6;

    default:
      return 0;
  }
}

static bool isMaternalMotion() {
  const act::Activity a = classifier.activity();

  return a == act::Activity::Walking ||
         a == act::Activity::SitStand ||
         a == act::Activity::Moving;
}

// ---------------- CONFIGURATION ----------------

static bool credentialsConfigured() {
  return strcmp(
             WIFI_SSID,
             "YOUR_2_4_GHZ_WIFI_SSID") != 0 &&
         strcmp(
             WIFI_PASSWORD,
             "YOUR_WIFI_PASSWORD") != 0 &&
         strcmp(
             TS_WRITE_KEY_CH1,
             "YOUR_CHANNEL_1_WRITE_KEY") != 0 &&
         strcmp(
             TS_WRITE_KEY_CH2,
             "YOUR_CHANNEL_2_WRITE_KEY") != 0;
}

static void halt(const char* message) {
  Serial.println(message);

  for (;;) {
    delay(1000);
  }
}

// ---------------- SENSOR ACQUISITION ----------------

bool readSensors() {
  sensors_event_t a;
  sensors_event_t g;
  sensors_event_t temp;

  // Adafruit_MPU6050 getEvent() returns void.
  // Sensor initialization is checked in setup().
  imu.getEvent(&a, &g, &temp);

  frame.t_ms = millis();

  frame.piezoL =
      ads.readADC_SingleEnded(1);  // A1 = LEFT

  frame.piezoR =
      ads.readADC_SingleEnded(0);  // A0 = RIGHT

  frame.ax = a.acceleration.x;
  frame.ay = a.acceleration.y;
  frame.az = a.acceleration.z;

  frame.gx = g.gyro.x;
  frame.gy = g.gyro.y;
  frame.gz = g.gyro.z;

  return true;
}

// ---------------- WIFI ----------------

// Non-blocking connection initiation.
// This function does not wait for Wi-Fi to connect.

void startWiFiConnection() {
  if (!credentialsConfigured()) {
    Serial.println("#CONFIG_WARNING,credentials_not_set");
    return;
  }

  if (WiFi.status() == WL_CONNECTED) {
    wifiOK = true;
    return;
  }

  wifiOK = false;

  Serial.println("#WIFI_CONNECT_START");

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void updateWiFiStatus() {
  wifiOK = WiFi.status() == WL_CONNECTED;

  if (wifiOK) {
    return;
  }

  const uint32_t nowMs = millis();

  if (nowMs - lastWifiAttemptMs >= cfg::WIFI_RETRY_MS) {
    lastWifiAttemptMs = nowMs;
    startWiFiConnection();
  }
}

// ---------------- THINGSPEAK ----------------

bool sendThingSpeak(
    unsigned long channelId,
    const char* writeKey,
    const char* channelName,
    const String& fields,
    long& entryId) {

  if (WiFi.status() != WL_CONNECTED) {
    Serial.print("#");
    Serial.print(channelName);
    Serial.println("_SKIP_WIFI");

    return false;
  }

  // Prototype only.
  // Certificate verification is disabled.
  secureClient.setInsecure();

  const String url =
      String("https://api.thingspeak.com/update?api_key=") +
      writeKey + "&" + fields;

  http.setTimeout(5000);

  if (!http.begin(secureClient, url)) {
    Serial.print("#");
    Serial.print(channelName);
    Serial.println("_HTTP_BEGIN_FAIL");

    return false;
  }

  const int httpCode = http.GET();

  const String response = http.getString();

  http.end();

  entryId = response.toInt();

  const bool ok =
      httpCode == HTTP_CODE_OK &&
      entryId > 0;

  Serial.print("#UPLOAD,");
  Serial.print(channelName);

  Serial.print(",channel=");
  Serial.print(channelId);

  Serial.print(",http=");
  Serial.print(httpCode);

  Serial.print(",response=");
  Serial.print(response);

  Serial.print(",status=");
  Serial.println(ok ? "OK" : "FAIL");

  return ok;
}

void uploadChannel1() {
  char fields[256];

  snprintf(
      fields,
      sizeof(fields),
      "field1=%d&field2=%d"
      "&field3=%.3f&field4=%.3f&field5=%.3f"
      "&field6=%.4f&field7=%.4f&field8=%.4f",
      frame.piezoL,
      frame.piezoR,
      frame.ax,
      frame.ay,
      frame.az,
      frame.gx,
      frame.gy,
      frame.gz
  );

  ch1OK = sendThingSpeak(
      TS_CHANNEL_ID_CH1,
      TS_WRITE_KEY_CH1,
      "C1",
      String(fields),
      ch1Entry
  );
}

void uploadChannel2() {
  char fields[180];

  snprintf(
      fields,
      sizeof(fields),
      "field1=%u&field2=%u"
      "&field3=%u&field4=%u"
      "&field5=%u&field6=%lu",
      currentActivityCode,
      maternalMotionFlag ? 1 : 0,
      leftEventThisInterval ? 1 : 0,
      rightEventThisInterval ? 1 : 0,
      combinedEventThisInterval ? 1 : 0,
      static_cast<unsigned long>(combinedEventCount)
  );

  ch2OK = sendThingSpeak(
      TS_CHANNEL_ID_CH2,
      TS_WRITE_KEY_CH2,
      "C2",
      String(fields),
      ch2Entry
  );

  leftEventThisInterval = false;
  rightEventThisInterval = false;
  combinedEventThisInterval = false;
}

// ---------------- SERIAL OUTPUT ----------------

void printSerialRow() {
  Serial.print(frame.t_ms);
  Serial.print(',');

  Serial.print(activityLabel());
  Serial.print(',');

  Serial.print(frame.piezoL);
  Serial.print(',');

  Serial.print(frame.piezoR);
  Serial.print(',');

  Serial.print(frame.ax, 3);
  Serial.print(',');

  Serial.print(frame.ay, 3);
  Serial.print(',');

  Serial.print(frame.az, 3);
  Serial.print(',');

  Serial.print(frame.gx, 4);
  Serial.print(',');

  Serial.print(frame.gy, 4);
  Serial.print(',');

  Serial.print(frame.gz, 4);
  Serial.print(',');

  Serial.print(leftEventThisInterval ? 1 : 0);
  Serial.print(',');

  Serial.print(rightEventThisInterval ? 1 : 0);
  Serial.print(',');

  Serial.print(combinedEventThisInterval ? 1 : 0);
  Serial.print(',');

  Serial.print(combinedEventCount);
  Serial.print(',');

  Serial.print(wifiOK ? 1 : 0);
  Serial.print(',');

  Serial.print(ch1OK ? 1 : 0);
  Serial.print(',');

  Serial.print(ch2OK ? 1 : 0);
  Serial.print(',');

  Serial.println(missedSampleSlots);
}

// ---------------- OLED ----------------

void drawOLED() {
  oled.clearDisplay();

  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);

  oled.setCursor(0, 0);

  oled.print("W:");
  oled.print(wifiOK ? "OK " : "-- ");

  oled.print(" C1:");
  oled.print(ch1OK ? "OK" : "--");

  oled.print(" C2:");
  oled.print(ch2OK ? "OK" : "--");

  oled.setCursor(0, 8);
  oled.print("ACT: ");
  oled.print(activityLabel());

  oled.setCursor(0, 16);

  oled.print("PL:");
  oled.print(frame.piezoL);

  oled.print(" PR:");
  oled.print(frame.piezoR);

  oled.setCursor(0, 24);

  oled.print("ACC ");
  oled.print(frame.ax, 1);
  oled.print(",");
  oled.print(frame.ay, 1);
  oled.print(",");
  oled.print(frame.az, 1);

  oled.setCursor(0, 32);

  oled.print("GYR ");
  oled.print(frame.gx, 2);
  oled.print(",");
  oled.print(frame.gy, 2);
  oled.print(",");
  oled.print(frame.gz, 2);

  oled.setCursor(0, 40);

  oled.print("LE:");
  oled.print(leftEventThisInterval ? "1" : "0");

  oled.print(" RE:");
  oled.print(rightEventThisInterval ? "1" : "0");

  oled.print(" CE:");
  oled.print(combinedEventCount);

  oled.setCursor(0, 48);

  oled.print("Samp:");
  oled.print(sampleCount);

  oled.print(" Miss:");
  oled.print(missedSampleSlots);

  oled.setCursor(0, 56);

  oled.print("C1#");
  oled.print(ch1Entry);

  oled.print(" C2#");
  oled.print(ch2Entry);

  oled.display();
}

// ---------------- SETUP ----------------

void setup() {
  Serial.begin(115200);
  delay(400);

  Serial.println();
  Serial.println("========================================");
  Serial.println("AMMA PROTO 4 V5 IMPROVED");
  Serial.println("ESP32-S3 + IMU + PIEZO + OLED + CLOUD");
  Serial.println("========================================");

  Serial.println(
      "#CSV,time_ms,activity,PL,PR,"
      "ax,ay,az,gx,gy,gz,"
      "LE,RE,CE,CE_count,W,C1,C2,missed_slots"
  );

  Wire.begin(cfg::SDA_PIN, cfg::SCL_PIN);
  Wire.setClock(cfg::I2C_HZ);

  Serial.println("#I2C_OK,SDA=8,SCL=9");

  if (!oled.begin(
          SSD1306_SWITCHCAPVCC,
          cfg::OLED_ADDR)) {
    halt("#OLED_FAIL");
  }

  Serial.println("#OLED_OK,address=0x3C");

  if (!ads.begin(cfg::ADS_ADDR, &Wire)) {
    halt("#ADS_FAIL");
  }

  ads.setGain(GAIN_ONE);
  ads.setDataRate(RATE_ADS1115_860SPS);

  Serial.println(
      "#ADS_OK,address=0x48,A1=LEFT,A0=RIGHT"
  );

  if (!imu.begin(cfg::MPU_ADDR, &Wire)) {
    halt("#MPU_FAIL");
  }

  imu.setAccelerometerRange(MPU6050_RANGE_8_G);
  imu.setGyroRange(MPU6050_RANGE_500_DEG);
  imu.setFilterBandwidth(MPU6050_BAND_21_HZ);

  Serial.println("#MPU_OK,address=0x68");

  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);

  oled.setCursor(0, 0);
  oled.println("AMMA PROTO 4 V5");
  oled.println("Starting...");
  oled.display();

  if (credentialsConfigured()) {
    startWiFiConnection();
  } else {
    Serial.println(
        "#CONFIG_WARNING,fill_credentials_before_cloud"
    );
  }

  const uint32_t nowMs = millis();

  nextSampleUs =
      micros() + cfg::SAMPLE_PERIOD_US;

  lastCh1Ms = nowMs;

  // First Channel 2 upload after 10 seconds.
  lastCh2Ms = nowMs - 10000;

  lastWifiAttemptMs = nowMs;

  Serial.println("#READY");
  Serial.println(
      "#CH1=sensor_values;CH2=activity_event_summary"
  );
}

// ---------------- MAIN LOOP ----------------

void loop() {
  const uint32_t nowUs = micros();

  if ((int32_t)(nowUs - nextSampleUs) >= 0) {
    const uint32_t lateness =
        nowUs - nextSampleUs;

    if (lateness > cfg::SAMPLE_PERIOD_US) {
      missedSampleSlots +=
          lateness / cfg::SAMPLE_PERIOD_US;

      nextSampleUs =
          nowUs + cfg::SAMPLE_PERIOD_US;
    } else {
      nextSampleUs +=
          cfg::SAMPLE_PERIOD_US;
    }

    if (readSensors()) {
      ++sampleCount;

      act::Sample s{
        frame.ax,
        frame.ay,
        frame.az,
        frame.gx,
        frame.gy,
        frame.gz
      };

      classifier.push(s);

      currentActivityCode = activityCode();

      maternalMotionFlag =
          isMaternalMotion();

      leftDetector.update(
          frame.piezoL,
          frame.t_ms
      );

      rightDetector.update(
          frame.piezoR,
          frame.t_ms
      );

      if (leftDetector.eventFlag) {
        leftEventThisInterval = true;

        Serial.print("#EVENT,LE,t_ms=");
        Serial.print(frame.t_ms);

        Serial.print(",peak_counts=");
        Serial.println(leftDetector.residualPeak);
      }

      if (rightDetector.eventFlag) {
        rightEventThisInterval = true;

        Serial.print("#EVENT,RE,t_ms=");
        Serial.print(frame.t_ms);

        Serial.print(",peak_counts=");
        Serial.println(rightDetector.residualPeak);
      }

      // Merge left/right triggers within 300 ms.
      // This is a mechanical-event candidate count,
      // not a validated fetal-kick count.

      if (leftDetector.eventFlag ||
          rightDetector.eventFlag) {

        if (lastCombinedEventMs == 0 ||
            frame.t_ms - lastCombinedEventMs > 300) {

          ++combinedEventCount;
          lastCombinedEventMs = frame.t_ms;
        }

        combinedEventThisInterval = true;
      }
    }
  }

  const uint32_t nowMs = millis();

  if (nowMs - lastSerialMs >=
      cfg::SERIAL_PERIOD_MS) {

    lastSerialMs = nowMs;
    printSerialRow();
  }

  if (nowMs - lastOledMs >=
      cfg::OLED_PERIOD_MS) {

    lastOledMs = nowMs;
    drawOLED();
  }

  updateWiFiStatus();

  if (credentialsConfigured() &&
      nowMs - lastCh1Ms >=
      cfg::TS_INTERVAL_MS) {

    lastCh1Ms = nowMs;
    uploadChannel1();
  }

  if (credentialsConfigured() &&
      nowMs - lastCh2Ms >=
      cfg::TS_INTERVAL_MS) {

    lastCh2Ms = nowMs;
    uploadChannel2();
  }
}