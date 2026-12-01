
#include "oled_display.h"

#include "config.h"

namespace amma {

OLEDDisplay::OLEDDisplay()
    : display(128, 64, &Wire, -1),
      initialized(false),
      lastUpdateMs(0) {
}


bool OLEDDisplay::begin() {
    if (!display.begin(
            SSD1306_SWITCHCAPVCC,
            cfg::OLED_ADDRESS)) {
        Serial.println("[OLED] Initialization failed");
        initialized = false;
        return false;
    }

    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println("AMMA V6");
    display.println("Initializing...");
    display.display();

    initialized = true;

    Serial.println("[OLED] Initialized");
    return true;
}


void OLEDDisplay::showStartup(const char* message) {
    if (!initialized) {
        return;
    }

    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(0, 0);

    display.println("AMMA V6");
    display.println("----------------");

    if (message != nullptr) {
        display.println(message);
    }

    display.display();
}


void OLEDDisplay::showWiFiConnected() {
    if (!initialized) {
        return;
    }

    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(0, 0);

    display.println("AMMA V6");
    display.println("WiFi Connected");

    display.display();
}


void OLEDDisplay::showError(const char* message) {
    if (!initialized) {
        return;
    }

    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(0, 0);

    display.println("SYSTEM ERROR");

    if (message != nullptr) {
        display.println(message);
    }

    display.display();
}


void OLEDDisplay::update(const DisplayData& data) {
    if (!initialized) {
        return;
    }

    const uint32_t now = millis();

    if (now - lastUpdateMs < cfg::OLED_UPDATE_INTERVAL_MS) {
        return;
    }

    lastUpdateMs = now;

    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(0, 0);

    drawHeader(data.systemState);

    drawActivity(data.activity.state);

    drawRMS(data.rms);

    drawPiezoCounters(data.eventCounters);

    drawCloudStatus(data.cloudStatus);

    display.display();
}


void OLEDDisplay::drawHeader(SystemState state) {
    display.print("AMMA ");
    display.print(systemStateToText(state));

    display.println();
    display.println("----------------");
}


void OLEDDisplay::drawActivity(ActivityState activity) {
    display.print("Activity: ");
    display.println(activityToText(activity));
}


void OLEDDisplay::drawRMS(const RMSData& rms) {
    if (!rms.valid) {
        display.println("Acc RMS: --");
        display.println("Gyro RMS: --");
        return;
    }

    display.print("Acc RMS: ");
    display.print(rms.accRMS, 2);
    display.println(" m/s2");

    display.print("Gyro RMS: ");
    display.print(rms.gyroRMS, 2);
    display.println(" rad/s");
}


void OLEDDisplay::drawPiezoCounters(
    const EventCounters& counters) {

    display.print("L:");
    display.print(counters.left);

    display.print(" R:");
    display.println(counters.right);

    display.print("Combined:");
    display.println(counters.combined);
}


void OLEDDisplay::drawCloudStatus(
    const CloudManagerStatus& cloud) {

    display.print("WiFi:");
    display.print(
        cloud.wifiConnected ? "ON " : "OFF "
    );

    display.print(" C1:");
    display.println(
        cloudStatusToText(cloud.channel1.status)
    );

    display.print("C2:");
    display.println(
        cloudStatusToText(cloud.channel2.status)
    );
}


const char* OLEDDisplay::activityToText(
    ActivityState activity) const {

    switch (activity) {
        case ActivityState::SITTING:
            return "Sitting";

        case ActivityState::STANDING:
            return "Standing";

        case ActivityState::WALKING:
            return "Walking";

        case ActivityState::LYING:
            return "Lying";

        case ActivityState::TRANSITION:
            return "Transition";

        case ActivityState::UNKNOWN:
        default:
            return "Unknown";
    }
}


const char* OLEDDisplay::systemStateToText(
    SystemState state) const {

    switch (state) {
        case SystemState::STARTING:
            return "Starting";

        case SystemState::INITIALIZING:
            return "Init";

        case SystemState::RUNNING:
            return "Run";

        case SystemState::DEGRADED:
            return "Degraded";

        case SystemState::ERROR:
        default:
            return "Error";
    }
}


const char* OLEDDisplay::cloudStatusToText(
    CloudStatus status) const {

    switch (status) {
        case CloudStatus::OK:
            return "OK";

        case CloudStatus::NOT_CONNECTED:
            return "OFF";

        case CloudStatus::ERROR:
            return "ERR";

        default:
            return "--";
    }
}


bool OLEDDisplay::isInitialized() const {
    return initialized;
}

} // namespace amma
