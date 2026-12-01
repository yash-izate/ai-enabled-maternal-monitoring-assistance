
#include "cloud_manager.h"

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>

#include "config.h"
#include "secrets.h"

namespace amma {

namespace {

constexpr uint32_t WIFI_CHECK_INTERVAL_MS = 2000;
constexpr uint32_t HTTP_TIMEOUT_MS = 5000;

const char* THINGSPEAK_URL =
    "https://api.thingspeak.com/update";

int activityToCode(ActivityState state) {
    switch (state) {
        case ActivityState::UNKNOWN:
            return 0;

        case ActivityState::SITTING:
            return 1;

        case ActivityState::STANDING:
            return 2;

        case ActivityState::WALKING:
            return 3;

        case ActivityState::LYING:
            return 4;

        case ActivityState::TRANSITION:
            return 5;

        default:
            return 0;
    }
}

int boolToInt(bool value) {
    return value ? 1 : 0;
}

} // anonymous namespace


CloudManager::CloudManager()
    : dataPending(false),
      initialized(false),
      lastChannel1UploadMs(0),
      lastChannel2UploadMs(0),
      lastWiFiCheckMs(0),
      channel1UploadInProgress(false),
      channel2UploadInProgress(false) {

    cloudStatus.wifiConnected = false;
}


bool CloudManager::begin() {
    initialized = true;

    cloudStatus.wifiConnected = false;

    cloudStatus.channel1.status = CloudStatus::NOT_CONNECTED;
    cloudStatus.channel2.status = CloudStatus::NOT_CONNECTED;

    WiFi.mode(WIFI_STA);
    WiFi.begin(
        secrets::WIFI_SSID,
        secrets::WIFI_PASSWORD
    );

    Serial.println("[CLOUD] Wi-Fi connection started");

    return true;
}


void CloudManager::queueData(const AMMAData& data) {
    // Keep only the latest snapshot.
    // Sensor acquisition must not wait for cloud transmission.
    queuedData = data;
    dataPending = true;
}


void CloudManager::updateWiFiStatus() {
    const uint32_t now = millis();

    if (now - lastWiFiCheckMs <
        WIFI_CHECK_INTERVAL_MS) {
        return;
    }

    lastWiFiCheckMs = now;

    cloudStatus.wifiConnected =
        (WiFi.status() == WL_CONNECTED);

    if (!cloudStatus.wifiConnected) {
        cloudStatus.channel1.status =
            CloudStatus::NOT_CONNECTED;

        cloudStatus.channel2.status =
            CloudStatus::NOT_CONNECTED;
    }
}


bool CloudManager::isChannelUploadDue(
    uint32_t currentTimeMs,
    uint32_t lastUploadTimeMs
) const {
    return (
        currentTimeMs - lastUploadTimeMs
        >= cfg::THINGSPEAK_UPLOAD_INTERVAL_MS
    );
}


void CloudManager::update() {
    if (!initialized) {
        return;
    }

    updateWiFiStatus();

    if (!cloudStatus.wifiConnected ||
        !dataPending) {
        return;
    }

    const uint32_t now = millis();

    // Channel 1 and Channel 2 are uploaded separately.
    // The configured interval must respect ThingSpeak
    // rate limits for each channel.
    if (!channel1UploadInProgress &&
        isChannelUploadDue(
            now,
            lastChannel1UploadMs
        )) {
        channel1UploadInProgress = true;

        uploadChannel1();

        lastChannel1UploadMs = millis();
        channel1UploadInProgress = false;
    }

    // Stagger the second channel to avoid simultaneous writes.
    if (!channel2UploadInProgress &&
        isChannelUploadDue(
            now,
            lastChannel2UploadMs
        )) {
        channel2UploadInProgress = true;

        uploadChannel2();

        lastChannel2UploadMs = millis();
        channel2UploadInProgress = false;
    }

    // Retain queued data until both channels have had
    // an upload attempt. A later queueData() call replaces
    // this snapshot with fresher sensor data.
    if (lastChannel1UploadMs != 0 &&
        lastChannel2UploadMs != 0) {
        dataPending = false;
    }
}


bool CloudManager::uploadChannel1() {
    if (WiFi.status() != WL_CONNECTED) {
        cloudStatus.channel1.status =
            CloudStatus::NOT_CONNECTED;
        return false;
    }

    WiFiClientSecure client;

    // Prototype only:
    // disables TLS certificate verification.
    // Replace with certificate validation before deployment.
    client.setInsecure();

    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);

    if (!http.begin(client, THINGSPEAK_URL)) {
        cloudStatus.channel1.status =
            CloudStatus::ERROR;
        return false;
    }

    http.addHeader(
        "Content-Type",
        "application/x-www-form-urlencoded"
    );

    const SensorSample& sensor =
        queuedData.sensorSample;

    String body;

    body += "api_key=";
    body += secrets::THINGSPEAK_CHANNEL1_WRITE_KEY;

    body += "&field1=";
    body += String(sensor.piezo.leftRaw);

    body += "&field2=";
    body += String(sensor.piezo.rightRaw);

    body += "&field3=";
    body += String(sensor.imu.accel.x, 3);

    body += "&field4=";
    body += String(sensor.imu.accel.y, 3);

    body += "&field5=";
    body += String(sensor.imu.accel.z, 3);

    body += "&field6=";
    body += String(sensor.imu.gyro.x, 3);

    body += "&field7=";
    body += String(sensor.imu.gyro.y, 3);

    body += "&field8=";
    body += String(sensor.imu.gyro.z, 3);

    const int httpCode = http.POST(body);

    String response = http.getString();
    http.end();

    const int entryId = response.toInt();

    const bool success =
        (httpCode >= 200 &&
         httpCode < 300 &&
         entryId > 0);

    updateChannelStatus(
        cloudStatus.channel1,
        success,
        httpCode,
        entryId
    );

    return success;
}


bool CloudManager::uploadChannel2() {
    if (WiFi.status() != WL_CONNECTED) {
        cloudStatus.channel2.status =
            CloudStatus::NOT_CONNECTED;
        return false;
    }

    WiFiClientSecure client;

    // Prototype only; certificate validation is disabled.
    client.setInsecure();

    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);

    if (!http.begin(client, THINGSPEAK_URL)) {
        cloudStatus.channel2.status =
            CloudStatus::ERROR;
        return false;
    }

    http.addHeader(
        "Content-Type",
        "application/x-www-form-urlencoded"
    );

    String body;

    body += "api_key=";
    body += secrets::THINGSPEAK_CHANNEL2_WRITE_KEY;

    body += "&field1=";
    body += String(
        activityToCode(
            queuedData.activity.state
        )
    );

    body += "&field2=";
    body += String(
        boolToInt(
            queuedData.activity.state ==
            ActivityState::WALKING
        )
    );

    body += "&field3=";
    body += String(
        boolToInt(
            queuedData.piezoStatus.eventDetected
        )
    );

    body += "&field4=";
    body += String(
        boolToInt(
            queuedData.piezoStatus.eventDetected
        )
    );

    body += "&field5=";
    body += String(
        boolToInt(
            queuedData.piezoStatus.eventDetected
        )
    );

    body += "&field6=";
    body += String(
        queuedData.eventCounters.combined
    );

    const int httpCode = http.POST(body);

    String response = http.getString();
    http.end();

    const int entryId = response.toInt();

    const bool success =
        (httpCode >= 200 &&
         httpCode < 300 &&
         entryId > 0);

    updateChannelStatus(
        cloudStatus.channel2,
        success,
        httpCode,
        entryId
    );

    return success;
}


void CloudManager::updateChannelStatus(
    CloudChannelStatus& status,
    bool success,
    int httpCode,
    int responseEntryId
) {
    status.httpCode = httpCode;
    status.responseEntryId = responseEntryId;
    status.lastAttemptMs = millis();

    if (success) {
        status.status = CloudStatus::OK;
        status.lastSuccessMs = millis();
    } else {
        status.status = CloudStatus::ERROR;
    }
}


CloudManagerStatus CloudManager::getStatus() const {
    return cloudStatus;
}


bool CloudManager::isWiFiConnected() const {
    return cloudStatus.wifiConnected;
}

} // namespace amma
