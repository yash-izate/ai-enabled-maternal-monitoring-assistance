
#ifndef AMMA_V6_OLED_DISPLAY_H
#define AMMA_V6_OLED_DISPLAY_H

#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#include "amma_types.h"

namespace amma {

class OLEDDisplay {
public:
    OLEDDisplay();

    // Initialize the OLED hardware.
    bool begin();

    // Display startup progress.
    void showStartup(const char* message);

    // Display Wi-Fi connected status.
    void showWiFiConnected();

    // Render the current system data.
    // Call at the configured display refresh interval.
    void update(const DisplayData& data);

    // Display a fatal initialization error.
    void showError(const char* message);

    bool isInitialized() const;

private:
    Adafruit_SSD1306 display;

    bool initialized;

    uint32_t lastUpdateMs;

    void drawHeader(
        SystemState state
    );

    void drawActivity(
        ActivityState activity
    );

    void drawRMS(
        const RMSData& rms
    );

    void drawPiezoCounters(
        const EventCounters& counters
    );

    void drawCloudStatus(
        const CloudManagerStatus& cloud
    );

    const char* activityToText(
        ActivityState activity
    ) const;

    const char* systemStateToText(
        SystemState state
    ) const;

    const char* cloudStatusToText(
        CloudStatus status
    ) const;
};

} // namespace amma

#endif
