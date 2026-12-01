
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_ADS1X15.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>

// =====================================================
// AMMA PROTO 4
// SENSOR + OLED + SERIAL + THINGSPEAK CHANNEL 1 & 2
//
// ESP32-S3
//
// ADS1115:
//   Address 0x48
//   Left piezo  -> A1
//   Right piezo -> A0
//
// MPU6050:
//   Address 0x68
//
// OLED:
//   SSD1306 128x64
//   Address 0x3C
//
// I2C:
//   SDA GPIO 8
//   SCL GPIO 9
// =====================================================


// =====================================================
// WIFI SETTINGS
// =====================================================

const char* WIFI_SSID = "Moto101";
const char* WIFI_PASSWORD = "223334444";


// =====================================================
// THINGSPEAK CHANNEL 1
// SENSOR READINGS
// =====================================================

const unsigned long CHANNEL_1_ID = 3465279;

const char* CHANNEL_1_WRITE_KEY =
  "ZDEJVDDDIPH8IVH4";


// =====================================================
// THINGSPEAK CHANNEL 2
// ANALYSIS / TEST VALUES
// =====================================================

const unsigned long CHANNEL_2_ID = 3604886;

const char* CHANNEL_2_WRITE_KEY =
  "9N652OLQA3BP1KE1";


// =====================================================
// I2C CONFIGURATION
// =====================================================

#define SDA_PIN 8
#define SCL_PIN 9

#define ADS_ADDR 0x48
#define MPU_ADDR 0x68

#define OLED_ADDR 0x3C


// =====================================================
// OLED CONFIGURATION
// =====================================================

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

Adafruit_SSD1306 display(
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &Wire,
  -1
);


// =====================================================
// SENSOR OBJECTS
// =====================================================

Adafruit_ADS1115 ads;
Adafruit_MPU6050 mpu;


// =====================================================
// SENSOR STATUS
// =====================================================

bool adsReady = false;
bool mpuReady = false;
bool oledReady = false;


// =====================================================
// SENSOR VARIABLES
// =====================================================

int16_t piezoLeftRaw = 0;
int16_t piezoRightRaw = 0;

float accelX = 0.0;
float accelY = 0.0;
float accelZ = 0.0;

float gyroX = 0.0;
float gyroY = 0.0;
float gyroZ = 0.0;


// =====================================================
// TIMING
// =====================================================

// Sensor output: 10 Hz
const unsigned long SENSOR_INTERVAL_MS = 100;

// Each ThingSpeak channel: 20 seconds
const unsigned long THINGSPEAK_INTERVAL_MS = 20000;

// OLED refresh
const unsigned long OLED_INTERVAL_MS = 300;

// Wi-Fi reconnect attempt
const unsigned long WIFI_RECONNECT_INTERVAL_MS = 10000;

unsigned long lastSensorRead = 0;
unsigned long lastOLEDUpdate = 0;
unsigned long lastWiFiReconnect = 0;

unsigned long nextChannel1Upload = 0;
unsigned long nextChannel2Upload = 0;


// =====================================================
// CLOUD STATUS
// =====================================================

// Status values:
// WAIT = not uploaded yet
// OK   = last upload accepted
// ERR  = last upload failed

String channel1Status = "WAIT";
String channel2Status = "WAIT";

long channel1LastEntry = 0;
long channel2LastEntry = 0;

int channel1LastHTTP = 0;
int channel2LastHTTP = 0;


// =====================================================
// CHANNEL 2 TEST MODE
// =====================================================

// Channel 2 fields are currently test placeholders.
// No activity or piezo-event detection is implemented.

const uint8_t ACTIVITY_UNKNOWN = 0;

uint8_t activityCode = ACTIVITY_UNKNOWN;

uint8_t maternalMotionFlag = 0;
uint8_t leftEventFlag = 0;
uint8_t rightEventFlag = 0;
uint8_t combinedEventFlag = 0;

unsigned long combinedEventCount = 0;


// =====================================================
// WIFI CONNECTION
// =====================================================

void connectWiFi()
{
  Serial.println();
  Serial.println("========== WIFI ==========");

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  WiFi.begin(
    WIFI_SSID,
    WIFI_PASSWORD
  );

  unsigned long startTime = millis();

  while (
    WiFi.status() != WL_CONNECTED &&
    millis() - startTime < 15000
  )
  {
    Serial.print(".");
    delay(500);
  }

  Serial.println();

  if (WiFi.status() == WL_CONNECTED)
  {
    Serial.println("#WIFI_OK");

    Serial.print("IP_ADDRESS=");
    Serial.println(WiFi.localIP());

    Serial.print("RSSI=");
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");
  }
  else
  {
    Serial.println("#WIFI_FAIL");
  }

  Serial.println("=========================");
}


// =====================================================
// WIFI RECONNECT
// =====================================================

void maintainWiFi()
{
  if (WiFi.status() == WL_CONNECTED)
  {
    return;
  }

  if (
    millis() - lastWiFiReconnect >=
    WIFI_RECONNECT_INTERVAL_MS
  )
  {
    lastWiFiReconnect = millis();

    Serial.println("#WIFI_RECONNECT");

    WiFi.disconnect();
    WiFi.begin(
      WIFI_SSID,
      WIFI_PASSWORD
    );
  }
}


// =====================================================
// READ SENSORS
// =====================================================

void readSensors()
{
  // ADS1115 A1 = Left piezo
  piezoLeftRaw =
    ads.readADC_SingleEnded(1);

  // ADS1115 A0 = Right piezo
  piezoRightRaw =
    ads.readADC_SingleEnded(0);


  // MPU6050
  sensors_event_t accel;
  sensors_event_t gyro;
  sensors_event_t temperature;

  mpu.getEvent(
    &accel,
    &gyro,
    &temperature
  );


  // Acceleration: m/s^2
  accelX = accel.acceleration.x;
  accelY = accel.acceleration.y;
  accelZ = accel.acceleration.z;


  // Gyroscope: rad/s
  gyroX = gyro.gyro.x;
  gyroY = gyro.gyro.y;
  gyroZ = gyro.gyro.z;
}


// =====================================================
// SERIAL CSV OUTPUT
// =====================================================

void printSensorData()
{
  Serial.print(millis());

  Serial.print(",");
  Serial.print(piezoLeftRaw);

  Serial.print(",");
  Serial.print(piezoRightRaw);

  Serial.print(",");
  Serial.print(accelX, 3);

  Serial.print(",");
  Serial.print(accelY, 3);

  Serial.print(",");
  Serial.print(accelZ, 3);

  Serial.print(",");
  Serial.print(gyroX, 4);

  Serial.print(",");
  Serial.print(gyroY, 4);

  Serial.print(",");
  Serial.print(gyroZ, 4);

  Serial.println();
}


// =====================================================
// OLED STATUS DISPLAY
// =====================================================

void updateOLED()
{
  if (!oledReady)
  {
    return;
  }

  display.clearDisplay();

  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);


  // ---------------------------------------------------
  // LINE 1: WIFI + CLOUD STATUS
  // ---------------------------------------------------

  display.setCursor(0, 0);

  display.print("W:");

  if (WiFi.status() == WL_CONNECTED)
  {
    display.print("OK");
  }
  else
  {
    display.print("OFF");
  }

  display.print(" C1:");
  display.print(channel1Status);

  display.print(" C2:");
  display.print(channel2Status);


  // ---------------------------------------------------
  // LINE 2: BASELINE MODE
  // ---------------------------------------------------

  display.setCursor(0, 9);

  display.print("MODE: SENSOR BASELINE");


  // ---------------------------------------------------
  // LINE 3: PIEZO
  // ---------------------------------------------------

  display.setCursor(0, 18);

  display.print("PL:");
  display.print(piezoLeftRaw);

  display.print(" PR:");
  display.print(piezoRightRaw);


  // ---------------------------------------------------
  // LINE 4: ACCELEROMETER
  // ---------------------------------------------------

  display.setCursor(0, 27);

  display.print("AX:");
  display.print(accelX, 1);

  display.print(" AY:");
  display.print(accelY, 1);

  display.print(" AZ:");
  display.print(accelZ, 1);


  // ---------------------------------------------------
  // LINE 5: GYROSCOPE
  // ---------------------------------------------------

  display.setCursor(0, 36);

  display.print("GX:");
  display.print(gyroX, 2);

  display.print(" GY:");
  display.print(gyroY, 2);

  display.print(" GZ:");
  display.print(gyroZ, 2);


  // ---------------------------------------------------
  // LINE 6: CHANNEL 2 TEST MODE
  // ---------------------------------------------------

  display.setCursor(0, 45);

  display.print("CH2: TEST VALUES");


  // ---------------------------------------------------
  // LINE 7: LAST ENTRY IDs
  // ---------------------------------------------------

  display.setCursor(0, 54);

  display.print("E1:");
  display.print(channel1LastEntry);

  display.print(" E2:");
  display.print(channel2LastEntry);


  display.display();
}


// =====================================================
// THINGSPEAK UPLOAD FUNCTION
// =====================================================

// Uses the verified Proto 2 method:
// HTTPS GET to /update
// Response body is plain-text entry ID.
//
// Prototype TLS setting:
// setInsecure() disables certificate verification.
// Do not use this for production deployment.

bool sendThingSpeak(
  unsigned long channelID,
  const char* writeKey,
  String fields,
  String channelName,
  String &status,
  long &lastEntry,
  int &lastHTTP
)
{
  Serial.println();
  Serial.print("===== ");
  Serial.print(channelName);
  Serial.println(" UPLOAD =====");


  if (WiFi.status() != WL_CONNECTED)
  {
    status = "ERR";

    Serial.print("#");
    Serial.print(channelName);
    Serial.println("_FAIL,reason=wifi_disconnected");

    return false;
  }


  // ---------------------------------------------------
  // BUILD URL
  // ---------------------------------------------------

  String url =
    "https://api.thingspeak.com/update";

  url += "?api_key=";
  url += writeKey;

  url += fields;


  // ---------------------------------------------------
  // PRINT SUBMITTED VALUES
  // ---------------------------------------------------

  Serial.print("#");
  Serial.print(channelName);
  Serial.print("_SEND,channel=");
  Serial.println(channelID);

  Serial.print("#");
  Serial.print(channelName);
  Serial.print("_FIELDS");
  Serial.println(fields);


  // ---------------------------------------------------
  // HTTPS CLIENT
  // ---------------------------------------------------

  WiFiClientSecure client;

  client.setInsecure();


  HTTPClient http;

  http.setTimeout(10000);


  if (!http.begin(client, url))
  {
    status = "ERR";

    Serial.print("#");
    Serial.print(channelName);
    Serial.println("_FAIL,reason=http_begin");

    return false;
  }


  // ---------------------------------------------------
  // HTTP GET
  // ---------------------------------------------------

  int httpCode = http.GET();

  lastHTTP = httpCode;


  Serial.print(channelName);
  Serial.print("_HTTP_CODE=");
  Serial.println(httpCode);


  // ---------------------------------------------------
  // RESPONSE
  // ---------------------------------------------------

  bool success = false;

  if (httpCode > 0)
  {
    String response = http.getString();

    response.trim();

    Serial.print(channelName);
    Serial.print("_RESPONSE=");
    Serial.println(response);


    long entryID = response.toInt();


    if (entryID > 0)
    {
      lastEntry = entryID;
      status = "OK";

      success = true;

      Serial.print("#");
      Serial.print(channelName);
      Serial.print("_OK,entry=");
      Serial.println(entryID);
    }
    else
    {
      status = "ERR";

      Serial.print("#");
      Serial.print(channelName);
      Serial.println("_FAIL,response=0");
    }
  }
  else
  {
    status = "ERR";

    Serial.print("#");
    Serial.print(channelName);
    Serial.print("_FAIL,http=");
    Serial.println(httpCode);

    Serial.print("HTTP_ERROR=");
    Serial.println(
      http.errorToString(httpCode)
    );
  }


  http.end();

  Serial.println("==========================");

  return success;
}


// =====================================================
// CHANNEL 1: SENSOR DATA
// =====================================================

void sendChannel1()
{
  String fields = "";

  fields += "&field1=";
  fields += String(piezoLeftRaw);

  fields += "&field2=";
  fields += String(piezoRightRaw);

  fields += "&field3=";
  fields += String(accelX, 3);

  fields += "&field4=";
  fields += String(accelY, 3);

  fields += "&field5=";
  fields += String(accelZ, 3);

  fields += "&field6=";
  fields += String(gyroX, 4);

  fields += "&field7=";
  fields += String(gyroY, 4);

  fields += "&field8=";
  fields += String(gyroZ, 4);


  sendThingSpeak(
    CHANNEL_1_ID,
    CHANNEL_1_WRITE_KEY,
    fields,
    "CH1",
    channel1Status,
    channel1LastEntry,
    channel1LastHTTP
  );
}


// =====================================================
// CHANNEL 2: BASELINE TEST DATA
// =====================================================

// These values are placeholders until the classifier
// and event detector are implemented and validated.

void sendChannel2()
{
  String fields = "";

  fields += "&field1=";
  fields += String(activityCode);

  fields += "&field2=";
  fields += String(maternalMotionFlag);

  fields += "&field3=";
  fields += String(leftEventFlag);

  fields += "&field4=";
  fields += String(rightEventFlag);

  fields += "&field5=";
  fields += String(combinedEventFlag);

  fields += "&field6=";
  fields += String(combinedEventCount);


  sendThingSpeak(
    CHANNEL_2_ID,
    CHANNEL_2_WRITE_KEY,
    fields,
    "CH2",
    channel2Status,
    channel2LastEntry,
    channel2LastHTTP
  );
}


// =====================================================
// SETUP
// =====================================================

void setup()
{
  Serial.begin(115200);

  delay(1500);


  Serial.println();
  Serial.println("====================================");
  Serial.println("AMMA PROTO 4");
  Serial.println("SENSOR + OLED + TWO THINGSPEAK CHANNELS");
  Serial.println("====================================");


  // ---------------------------------------------------
  // I2C
  // ---------------------------------------------------

  Wire.begin(
    SDA_PIN,
    SCL_PIN
  );

  Wire.setClock(400000);

  Serial.println("#I2C_OK,SDA=8,SCL=9");


  // ---------------------------------------------------
  // OLED
  // ---------------------------------------------------

  oledReady = display.begin(
    SSD1306_SWITCHCAPVCC,
    OLED_ADDR
  );

  if (oledReady)
  {
    Serial.println("#OLED_OK,address=0x3C");

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);

    display.setTextSize(2);
    display.setCursor(20, 10);
    display.println("AMMA");

    display.setTextSize(1);
    display.setCursor(10, 35);
    display.println("PROTO 4 SENSOR");

    display.display();
  }
  else
  {
    Serial.println("#OLED_FAIL,address=0x3C");
  }


  // ---------------------------------------------------
  // ADS1115
  // ---------------------------------------------------

  Serial.println("Initializing ADS1115...");

  adsReady = ads.begin(
    ADS_ADDR,
    &Wire
  );

  if (adsReady)
  {
    ads.setGain(GAIN_ONE);

    ads.setDataRate(
      RATE_ADS1115_860SPS
    );

    Serial.println("#ADS_OK,address=0x48");
  }
  else
  {
    Serial.println("#ADS_FAIL,address=0x48");
  }


  // ---------------------------------------------------
  // MPU6050
  // ---------------------------------------------------

  Serial.println("Initializing MPU6050...");

  mpuReady = mpu.begin(
    MPU_ADDR,
    &Wire
  );

  if (mpuReady)
  {
    mpu.setAccelerometerRange(
      MPU6050_RANGE_8_G
    );

    mpu.setGyroRange(
      MPU6050_RANGE_500_DEG
    );

    mpu.setFilterBandwidth(
      MPU6050_BAND_21_HZ
    );

    Serial.println("#MPU_OK,address=0x68");
  }
  else
  {
    Serial.println("#MPU_FAIL,address=0x68");
  }


  // ---------------------------------------------------
  // SENSOR CHECK
  // ---------------------------------------------------

  if (!adsReady || !mpuReady)
  {
    Serial.println("#SENSOR_INIT_ERROR");

    Serial.println(
      "Check sensor wiring and I2C addresses."
    );
  }


  // ---------------------------------------------------
  // SERIAL CSV HEADER
  // ---------------------------------------------------

  Serial.println();

  Serial.println(
    "time_ms,piezo_left,piezo_right,"
    "accel_x,accel_y,accel_z,"
    "gyro_x,gyro_y,gyro_z"
  );


  // ---------------------------------------------------
  // WIFI
  // ---------------------------------------------------

  connectWiFi();


  // ---------------------------------------------------
  // UPLOAD SCHEDULE
  // ---------------------------------------------------

  unsigned long now = millis();

  // Channel 1 first upload after 20 seconds
  nextChannel1Upload =
    now + THINGSPEAK_INTERVAL_MS;

  // Channel 2 first upload after 10 seconds.
  // This staggers the two HTTP requests.
  nextChannel2Upload =
    now + 10000;


  lastSensorRead = millis();
  lastOLEDUpdate = millis();

  Serial.println("#READY");

  Serial.println(
    "Channel 1 = sensor values"
  );

  Serial.println(
    "Channel 2 = baseline test values"
  );

  Serial.println(
    "Each channel uploads every 20 seconds."
  );
}


// =====================================================
// MAIN LOOP
// =====================================================

void loop()
{
  unsigned long now = millis();


  // ---------------------------------------------------
  // SENSOR ACQUISITION
  // ---------------------------------------------------

  if (
    now - lastSensorRead >=
    SENSOR_INTERVAL_MS
  )
  {
    lastSensorRead = now;


    if (adsReady && mpuReady)
    {
      readSensors();

      printSensorData();
    }
  }


  // ---------------------------------------------------
  // WIFI MAINTENANCE
  // ---------------------------------------------------

  maintainWiFi();


  // ---------------------------------------------------
  // CHANNEL 1 UPLOAD
  // ---------------------------------------------------

  if (
    (int32_t)(now - nextChannel1Upload) >= 0
  )
  {
    nextChannel1Upload +=
      THINGSPEAK_INTERVAL_MS;


    if (adsReady && mpuReady)
    {
      sendChannel1();
    }
    else
    {
      channel1Status = "ERR";

      Serial.println(
        "#CH1_SKIP,reason=sensor_not_ready"
      );
    }
  }


  // ---------------------------------------------------
  // CHANNEL 2 UPLOAD
  // ---------------------------------------------------

  if (
    (int32_t)(now - nextChannel2Upload) >= 0
  )
  {
    nextChannel2Upload +=
      THINGSPEAK_INTERVAL_MS;


    if (adsReady && mpuReady)
    {
      sendChannel2();
    }
    else
    {
      channel2Status = "ERR";

      Serial.println(
        "#CH2_SKIP,reason=sensor_not_ready"
      );
    }
  }


  // ---------------------------------------------------
  // OLED REFRESH
  // ---------------------------------------------------

  if (
    millis() - lastOLEDUpdate >=
    OLED_INTERVAL_MS
  )
  {
    lastOLEDUpdate = millis();

    updateOLED();
  }
}
