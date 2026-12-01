/*
 AMMA Prototype 4 - ESP32-S3
 Dual piezo + single MPU6050 + local maternal activity classification +
 preliminary piezo event candidates + two ThingSpeak channels.

 Hardware inherited from reviewed Prototype 3 logger:
   ESP32-S3
   I2C SDA=GPIO8, SCL=GPIO9
   MPU6050=0x68
   ADS1115=0x48; Left=A1, Right=A0
   SSD1306 OLED=0x3C
 Verify these connections against the actual Prototype 4 wiring before power-up.

 Required Arduino libraries:
   Adafruit MPU6050, Adafruit Unified Sensor
   Adafruit ADS1X15
   Adafruit SSD1306, Adafruit GFX
   ESP32 Arduino core (WiFi, HTTPClient, WiFiClientSecure)

 Put activity_classifier.h (the reviewed Proto-3 header) and secrets.h
 beside this sketch. Do not publish secrets.h.

 IMPORTANT:
 - This is an engineering/balloon-test baseline, not a validated fetal-kick detector.
 - ADS1115 single-ended values are raw counts, not force or calibrated voltage.
 - OLED I2C updates and ADS conversion timing can affect actual sample cadence.
   The firmware logs measured intervals and missed scheduling periods.
 - ThingSpeak is low-rate visualization. Use serial CSV for high-rate trials.
*/

#include <Arduino.h>
#include <string.h>
#include <Wire.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Adafruit_ADS1X15.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "activity_classifier.h"
#include "secrets.h"

// ------------------------- Fixed hardware/schema -------------------------
static constexpr uint8_t PIN_SDA = 8;
static constexpr uint8_t PIN_SCL = 9;
static constexpr uint8_t MPU_ADDR = 0x68;
static constexpr uint8_t ADS_ADDR = 0x48;
static constexpr uint8_t OLED_ADDR = 0x3C;

static constexpr uint32_t SAMPLE_HZ = 100;       // classifier was trained/replayed at 100 Hz
static constexpr uint32_t SAMPLE_US = 1000000UL / SAMPLE_HZ;
static constexpr uint32_t OLED_REFRESH_MS = 1000;
static constexpr uint32_t CLOUD_INTERVAL_MS = 20000; // 20 s/channel; respect account limits
static constexpr uint32_t HTTP_TIMEOUT_MS = 7000;

// Channel IDs confirmed from the user's channel settings screenshots.
static constexpr uint32_t TS_SENSOR_CHANNEL = 3465279UL;
static constexpr uint32_t TS_ANALYSIS_CHANNEL = 3604886UL;

// Initial threshold ONLY for first bench characterization.
// Tune from recorded baseline/tap distributions; not a clinical threshold.
static constexpr float PIEZO_MIN_EVENT_COUNTS = 180.0f;
static constexpr float PIEZO_NOISE_MULTIPLIER = 6.0f;
static constexpr uint32_t PIEZO_REFRACTORY_MS = 350;
static constexpr uint32_t COMBINED_EVENT_MERGE_MS = 250;
static constexpr uint32_t COMBINED_EVENT_REFRACTORY_MS = 600;

// For a valid TLS connection, secrets.h must contain the current trusted
// root CA certificate for api.thingspeak.com. Do NOT use setInsecure().
Adafruit_MPU6050 mpu;
Adafruit_ADS1115 ads;
Adafruit_SSD1306 oled(128, 64, &Wire, -1);
act::Classifier classifier;

bool mpuReady = false, adsReady = false, oledReady = false;
volatile bool sensorCloudOK = false, analysisCloudOK = false;
volatile int lastSensorHTTP = 0, lastAnalysisHTTP = 0;
uint32_t lastWiFiDiagMs = 0;
uint32_t sampleNumber = 0;
uint32_t missedSamplePeriods = 0;
uint32_t lastSampleUs = 0;
uint32_t lastOledMs = 0;

// Latest acquired data, shared with the cloud task.
struct SensorSnapshot {
  uint32_t sampleMs;
  int16_t piezoL, piezoR;
  float ax, ay, az, gx, gy, gz;
  uint8_t activity;
  uint8_t maternalMotion;
};
SensorSnapshot latest{};
portMUX_TYPE snapshotMux = portMUX_INITIALIZER_UNLOCKED;

// Analysis flags are latched until Channel 2 has successfully uploaded them.
struct AnalysisSnapshot {
  uint8_t activity;
  uint8_t maternalMotion;
  uint8_t leftFlag;
  uint8_t rightFlag;
  uint8_t combinedFlag;
  uint32_t eventCount;
  uint32_t leftGeneration;
  uint32_t rightGeneration;
  uint32_t combinedGeneration;
  bool balloonMode;
};
AnalysisSnapshot analysis{};
portMUX_TYPE analysisMux = portMUX_INITIALIZER_UNLOCKED;

bool balloonMode = false;
bool oledEnabled = true;
uint32_t totalCombinedEvents = 0;
uint32_t lastLeftEventMs = 0, lastRightEventMs = 0;
uint32_t lastCombinedEventMs = 0;
bool leftArmed = true, rightArmed = true;

// Adaptive baseline/noise tracker for each piezo. The event threshold is
// deliberately explicit and adjustable; it must be tuned with real trials.
struct PiezoDetector {
  float baseline = 0.0f;
  float noiseAbs = 0.0f;
  bool initialized = false;
  bool armed = true;
  uint32_t lastTriggerMs = 0;
  float lastDeviation = 0.0f;
};
PiezoDetector detL, detR;

static const char* activityText(uint8_t code) {
  switch (code) {
    case 1: return "Sitting";
    case 2: return "Standing";
    case 3: return "Walking";
    case 4: return "Lying";
    case 5: return "Sit/Stand";
    case 6: return "Moving";
    default: return "Unknown";
  }
}

static bool isMaternalMotion(act::Activity a) {
  return a == act::Activity::Walking ||
         a == act::Activity::Moving ||
         a == act::Activity::SitStand;
}

static uint8_t activityCode(act::Activity a) {
  // Stable numeric mapping for Channel 2; matches the reviewed classifier enum.
  return static_cast<uint8_t>(a);
}

void updatePiezoDetector(PiezoDetector& d, int16_t raw, bool isLeft, uint32_t nowMs) {
  if (!d.initialized) {
    d.baseline = raw;
    d.noiseAbs = 1.0f;
    d.initialized = true;
    return;
  }

  const float deviation = (float)raw - d.baseline;
  const float absDev = fabsf(deviation);
  d.lastDeviation = deviation;

  const float threshold = max(PIEZO_MIN_EVENT_COUNTS,
                             d.noiseAbs * PIEZO_NOISE_MULTIPLIER);

  // Trigger only on a rising crossing, with per-sensor refractory time.
  const bool above = absDev >= threshold;
  if (above && d.armed && (nowMs - d.lastTriggerMs >= PIEZO_REFRACTORY_MS)) {
    d.armed = false;
    d.lastTriggerMs = nowMs;

    portENTER_CRITICAL(&analysisMux);
    if (isLeft) {
      analysis.leftFlag = 1;
      analysis.leftGeneration++;
    } else {
      analysis.rightFlag = 1;
      analysis.rightGeneration++;
    }
    analysis.combinedFlag = 1;
    analysis.combinedGeneration++;
    portEXIT_CRITICAL(&analysisMux);

    // Count a combined physical event once, even if both sensors respond.
    if (nowMs - lastCombinedEventMs >= COMBINED_EVENT_REFRACTORY_MS) {
      lastCombinedEventMs = nowMs;
      totalCombinedEvents++;
      portENTER_CRITICAL(&analysisMux);
      analysis.eventCount = totalCombinedEvents;
      portEXIT_CRITICAL(&analysisMux);
    }
  }

  if (!above) d.armed = true;

  // Freeze baseline during a detected transient; otherwise track slowly.
  if (!above) {
    d.baseline += 0.003f * deviation;
    d.noiseAbs += 0.02f * (absDev - d.noiseAbs);
    if (d.noiseAbs < 1.0f) d.noiseAbs = 1.0f;
  }
}

void publishSnapshot(const SensorSnapshot& s) {
  portENTER_CRITICAL(&snapshotMux);
  latest = s;
  portEXIT_CRITICAL(&snapshotMux);
}

SensorSnapshot getSensorSnapshot() {
  SensorSnapshot s;
  portENTER_CRITICAL(&snapshotMux);
  s = latest;
  portEXIT_CRITICAL(&snapshotMux);
  return s;
}

AnalysisSnapshot getAnalysisSnapshot() {
  AnalysisSnapshot a;
  portENTER_CRITICAL(&analysisMux);
  a = analysis;
  a.balloonMode = balloonMode;
  portEXIT_CRITICAL(&analysisMux);
  return a;
}

void clearLatchedAnalysisAfterSuccessfulUpload(const AnalysisSnapshot& uploaded) {
  portENTER_CRITICAL(&analysisMux);
  // Clear only flags represented in the successful entry. If a new event
  // occurred while HTTPS was in progress, its generation differs and remains latched.
  if (analysis.leftGeneration == uploaded.leftGeneration) analysis.leftFlag = 0;
  if (analysis.rightGeneration == uploaded.rightGeneration) analysis.rightFlag = 0;
  if (analysis.combinedGeneration == uploaded.combinedGeneration) analysis.combinedFlag = 0;
  portEXIT_CRITICAL(&analysisMux);
}

void updateOLED(const SensorSnapshot& s, const AnalysisSnapshot& a) {
  if (!oledReady) return;
  bool wifiConnected = WiFi.status() == WL_CONNECTED;
  bool cloudOK = sensorCloudOK && analysisCloudOK;
  const char* cloudText = cloudOK ? "TS:OK" :
      ((sensorCloudOK || analysisCloudOK) ? "TS:PART" :
       ((lastSensorHTTP != 0 || lastAnalysisHTTP != 0) ? "TS:ERR" : "TS:WAIT"));
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(0, 0);
  oled.printf("WiFi:%s %s", wifiConnected ? "OK" : "--", cloudText);
  oled.setTextSize(2);
  oled.setCursor(0, 9);
  oled.print(activityText(s.activity));
  oled.setTextSize(1);
  oled.setCursor(0, 26);
  oled.printf("PZ L:%d R:%d", s.piezoL, s.piezoR);
  oled.setCursor(0, 35);
  oled.printf("A %+.1f %+.1f %+.1f", s.ax, s.ay, s.az);
  oled.setCursor(0, 44);
  oled.printf("G %+.2f %+.2f %+.2f", s.gx, s.gy, s.gz);
  oled.setCursor(0, 53);
  oled.printf("E:%lu L%d R%d C%d", (unsigned long)a.eventCount,
              a.leftFlag, a.rightFlag, a.combinedFlag);
  oled.display();
}

void printSerialHeader() {
  Serial.println(F("time_ms,sample_interval_us,missed_periods,piezo_left_counts,piezo_right_counts,acc_x_m_s2,acc_y_m_s2,acc_z_m_s2,gyro_x_rad_s,gyro_y_rad_s,gyro_z_rad_s,activity_code,maternal_motion_flag,left_event_flag,right_event_flag,combined_event_flag,event_count,test_mode"));
}

void processSerialCommands() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == 'b' || c == 'B') {
      portENTER_CRITICAL(&analysisMux);
      balloonMode = true;
      portEXIT_CRITICAL(&analysisMux);
      Serial.println(F("#MODE,BALLOON_TEST"));
    } else if (c == 'n' || c == 'N') {
      portENTER_CRITICAL(&analysisMux);
      balloonMode = false;
      portEXIT_CRITICAL(&analysisMux);
      Serial.println(F("#MODE,NORMAL"));
    } else if (c == 'c' || c == 'C') {
      totalCombinedEvents = 0;
      portENTER_CRITICAL(&analysisMux);
      analysis.eventCount = 0;
      portEXIT_CRITICAL(&analysisMux);
      Serial.println(F("#EVENT_COUNT_RESET"));
    } else if (c == 'o' || c == 'O') {
      oledEnabled = !oledEnabled;
      Serial.printf("#OLED,%s\n", oledEnabled ? "ON" : "OFF");
    } else if (c == 'h' || c == 'H' || c == '?') {
      Serial.println(F("#COMMANDS,b=balloon test,n=normal,c=clear event count,o=toggle OLED,h=help"));
    }
  }
}

bool connectWiFiNonBlocking() {
  if (WiFi.status() == WL_CONNECTED) return true;
  static uint32_t lastAttemptMs = 0;
  if (lastAttemptMs != 0 && millis() - lastAttemptMs < 10000) return false;
  lastAttemptMs = millis();
  Serial.printf("#WIFI,connecting,%s\n", AMMA_WIFI_SSID);
  WiFi.begin(AMMA_WIFI_SSID, AMMA_WIFI_PASSWORD);
  return false;
}

String encodeFormValue(const String& input) {
  String out;
  const char* hex = "0123456789ABCDEF";
  for (size_t i = 0; i < input.length(); ++i) {
    uint8_t c = (uint8_t)input[i];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += hex[(c >> 4) & 0x0F];
      out += hex[c & 0x0F];
    }
  }
  return out;
}

int postThingSpeak(uint32_t channelId, const char* writeKey,
                   const String& bodyFields) {
  if (WiFi.status() != WL_CONNECTED) return -1000;

  WiFiClientSecure secureClient;
  secureClient.setCACert(AMMA_THINGSPEAK_ROOT_CA);
  secureClient.setTimeout(HTTP_TIMEOUT_MS / 1000);

  HTTPClient http;
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setTimeout(HTTP_TIMEOUT_MS);

  if (!http.begin(secureClient, "https://api.thingspeak.com/update")) {
    return -1001;
  }

  String payload = "api_key=" + String(writeKey) + "&" + bodyFields;
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  int code = http.POST(payload);
  String response = (code > 0) ? http.getString() : "";
  String errorText = (code < 0) ? http.errorToString(code) : "";
  http.end();
  response.trim();
  long entryId = response.toInt();
  bool ok = (code == HTTP_CODE_OK && entryId > 0);
  if (channelId == TS_SENSOR_CHANNEL) {
    sensorCloudOK = ok;
    lastSensorHTTP = ok ? HTTP_CODE_OK : code;
  } else if (channelId == TS_ANALYSIS_CHANNEL) {
    analysisCloudOK = ok;
    lastAnalysisHTTP = ok ? HTTP_CODE_OK : code;
  }
  if (ok) {
    Serial.printf("#TS_OK,channel=%lu,entry=%ld,http=%d\n",
                  (unsigned long)channelId, entryId, code);
    return (int)entryId;
  }
  Serial.printf("#TS_FAIL,channel=%lu,http=%d,response=%s,error=%s\n",
                (unsigned long)channelId, code, response.c_str(), errorText.c_str());
  return code == HTTP_CODE_OK ? 0 : code;
}

void thingSpeakTask(void* parameter) {
  uint32_t lastSensorUpload = 0;
  uint32_t lastAnalysisUpload = 0;
  bool firstCycle = true;

  for (;;) {
    connectWiFiNonBlocking();
    const uint32_t now = millis();
    if (now - lastWiFiDiagMs >= 5000) {
      lastWiFiDiagMs = now;
      if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("#WIFI_OK,ip=%s,rssi=%d\n",
                      WiFi.localIP().toString().c_str(), WiFi.RSSI());
      } else {
        Serial.printf("#WIFI_WAIT,status=%d\n", (int)WiFi.status());
      }
    }
    if (WiFi.status() == WL_CONNECTED) {
      if (firstCycle || now - lastSensorUpload >= CLOUD_INTERVAL_MS) {
        SensorSnapshot s = getSensorSnapshot();
        String fields;
        fields.reserve(180);
        fields += "field1=" + String(s.piezoL);
        fields += "&field2=" + String(s.piezoR);
        fields += "&field3=" + String(s.ax, 3);
        fields += "&field4=" + String(s.ay, 3);
        fields += "&field5=" + String(s.az, 3);
        fields += "&field6=" + String(s.gx, 4);
        fields += "&field7=" + String(s.gy, 4);
        fields += "&field8=" + String(s.gz, 4);

        Serial.printf("#TS_SEND,channel=%lu,type=sensor,fields=%s\n",
                      (unsigned long)TS_SENSOR_CHANNEL, fields.c_str());
        int result = postThingSpeak(TS_SENSOR_CHANNEL,
                                   AMMA_TS_SENSOR_WRITE_KEY, fields);
        lastSensorUpload = millis(); // throttle failed/rejected attempts too
      }

      // Stagger the second channel so two HTTPS transactions do not start together.
      if (firstCycle || now - lastAnalysisUpload >= CLOUD_INTERVAL_MS) {
        AnalysisSnapshot a = getAnalysisSnapshot();
        String fields;
        fields.reserve(180);
        fields += "field1=" + String(a.activity);
        fields += "&field2=" + String(a.maternalMotion);
        fields += "&field3=" + String(a.leftFlag);
        fields += "&field4=" + String(a.rightFlag);
        fields += "&field5=" + String(a.combinedFlag);
        fields += "&field6=" + String(a.eventCount);
        String mode = a.balloonMode ? "AMMA_PROTO4_BALLOON_TEST" : "AMMA_PROTO4_NORMAL";
        fields += "&status=" + encodeFormValue(mode);

        Serial.printf("#TS_SEND,channel=%lu,type=analysis,fields=%s\n",
                      (unsigned long)TS_ANALYSIS_CHANNEL, fields.c_str());
        int result = postThingSpeak(TS_ANALYSIS_CHANNEL,
                                   AMMA_TS_ANALYSIS_WRITE_KEY, fields);
        lastAnalysisUpload = millis(); // throttle failed/rejected attempts too
        if (result > 0) {
          clearLatchedAnalysisAfterSuccessfulUpload(a);
        }
      }
      firstCycle = false;
    }
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}

void setup() {
  Serial.begin(460800);
  delay(1200);
  Serial.println();
  Serial.println(F("#SERIAL_ONLINE,baud=460800"));
  printSerialHeader();
  Serial.println(F("#AMMA_PROTO4_BOOT"));

  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);

  adsReady = ads.begin(ADS_ADDR, &Wire);
  if (adsReady) {
    ads.setGain(GAIN_ONE);
    ads.setDataRate(RATE_ADS1115_860SPS);
  }

  mpuReady = mpu.begin(MPU_ADDR, &Wire);
  if (mpuReady) {
    mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu.setGyroRange(MPU6050_RANGE_500_DEG);
    mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
  }

  oledReady = oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  if (oledReady) {
    oled.clearDisplay();
    oled.setTextColor(SSD1306_WHITE);
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.println("Starting sensors");
    oled.println("WiFi pending...");
    oled.display();
  }

  if (!adsReady || !mpuReady) {
    Serial.printf("#FATAL,ADS=%d,MPU=%d\n", adsReady, mpuReady);
    while (true) delay(1000);
  }

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);
  Serial.printf("#WIFI_CONFIG,ssid=%s,password_length=%u\n",
                AMMA_WIFI_SSID, (unsigned)strlen(AMMA_WIFI_PASSWORD));
  WiFi.begin(AMMA_WIFI_SSID, AMMA_WIFI_PASSWORD);

  // Cloud runs on the other ESP32-S3 core. Network delays do not block
  // the sensor/classifier loop, though I2C/OLED timing still requires testing.
  xTaskCreatePinnedToCore(thingSpeakTask, "ThingSpeak", 8192, nullptr, 1, nullptr, 0);

  Serial.printf("#READY,ADS=OK,MPU=OK,OLED=%s,SAMPLE_HZ=%lu\n",
                oledReady ? "OK" : "NOT_FOUND", (unsigned long)SAMPLE_HZ);
  Serial.println(F("#SERIAL_COMMANDS,b=balloon,n=normal,c=reset_count,h=help"));
}

void loop() {
  processSerialCommands();

  static uint32_t nextSampleUs = micros();
  uint32_t nowUs = micros();
  if ((int32_t)(nowUs - nextSampleUs) < 0) {
    delayMicroseconds(100);
    return;
  }

  if (lastSampleUs != 0) {
    uint32_t interval = nowUs - lastSampleUs;
    if (interval > (SAMPLE_US + SAMPLE_US / 2)) missedSamplePeriods++;
  } else {
    lastSampleUs = nowUs;
  }

  nextSampleUs += SAMPLE_US;
  if ((int32_t)(micros() - nextSampleUs) >= 0) {
    // Do not burst/catch-up after an overrun; restart schedule from now.
    nextSampleUs = micros() + SAMPLE_US;
    missedSamplePeriods++;
  }

  sensors_event_t accel, gyro, temp;
  mpu.getEvent(&accel, &gyro, &temp);

  // ADS1115 reads are blocking conversions. The actual two-channel rate and
  // interval must be measured on the assembled circuit.
  int16_t piezoL = ads.readADC_SingleEnded(1); // ADS A1 = left
  int16_t piezoR = ads.readADC_SingleEnded(0); // ADS A0 = right

  const uint32_t sampleMs = millis();
  updatePiezoDetector(detL, piezoL, true, sampleMs);
  updatePiezoDetector(detR, piezoR, false, sampleMs);

  act::Sample imuSample = {
    accel.acceleration.x, accel.acceleration.y, accel.acceleration.z,
    gyro.gyro.x, gyro.gyro.y, gyro.gyro.z
  };
  if (classifier.push(imuSample)) {
    act::Activity a = classifier.activity();
    portENTER_CRITICAL(&analysisMux);
    analysis.activity = activityCode(a);
    analysis.maternalMotion = isMaternalMotion(a) ? 1 : 0;
    portEXIT_CRITICAL(&analysisMux);
  }

  SensorSnapshot s;
  s.sampleMs = sampleMs;
  s.piezoL = piezoL;
  s.piezoR = piezoR;
  s.ax = accel.acceleration.x;
  s.ay = accel.acceleration.y;
  s.az = accel.acceleration.z;
  s.gx = gyro.gyro.x;
  s.gy = gyro.gyro.y;
  s.gz = gyro.gyro.z;
  s.activity = analysis.activity;
  s.maternalMotion = analysis.maternalMotion;
  publishSnapshot(s);

  uint32_t intervalUs = lastSampleUs ? nowUs - lastSampleUs : 0;
  lastSampleUs = nowUs;
  sampleNumber++;

  AnalysisSnapshot a = getAnalysisSnapshot();
  static uint32_t lastLoopDiagMs = 0;
  if (sampleMs - lastLoopDiagMs >= 5000) {
    lastLoopDiagMs = sampleMs;
    Serial.printf("#LIVE,activity=%u,piezoL=%d,piezoR=%d,missed=%lu,wifi=%d,ts1=%d,ts2=%d\n",
      s.activity, piezoL, piezoR, (unsigned long)missedSamplePeriods,
      (int)WiFi.status(), (int)sensorCloudOK, (int)analysisCloudOK);
  }

  // CSV is emitted for high-rate local capture. Keep baud high and use the
  // matching Proto-4 Python recorder; cloud charts are not raw waveform logs.
  Serial.printf("%lu,%lu,%lu,%d,%d,%.4f,%.4f,%.4f,%.5f,%.5f,%.5f,%u,%u,%u,%u,%u,%lu,%u\n",
    (unsigned long)sampleMs, (unsigned long)intervalUs,
    (unsigned long)missedSamplePeriods, piezoL, piezoR,
    s.ax, s.ay, s.az, s.gx, s.gy, s.gz,
    s.activity, s.maternalMotion, a.leftFlag, a.rightFlag,
    a.combinedFlag, (unsigned long)a.eventCount, a.balloonMode ? 1 : 0);

  if (oledReady && oledEnabled && millis() - lastOledMs >= OLED_REFRESH_MS) {
    lastOledMs = millis();
    updateOLED(s, a);
  }
}
