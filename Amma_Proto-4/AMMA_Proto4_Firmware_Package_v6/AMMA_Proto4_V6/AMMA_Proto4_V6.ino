
#include <Arduino.h>

#include "config.h"
#include "amma_types.h"

#include "sensor_manager.h"
#include "signal_processor.h"
#include "activity_classifier.h"
#include "piezo_event_detector.h"
#include "cloud_manager.h"
#include "oled_display.h"

using namespace amma;


// --------------------------------------------------
// Module instances
// --------------------------------------------------

SensorManager sensorManager;
SignalProcessor signalProcessor;
ActivityClassifier activityClassifier;
PiezoEventDetector piezoDetector;
CloudManager cloudManager;
OLEDDisplay oledDisplay;


// --------------------------------------------------
// Runtime data
// --------------------------------------------------

SensorSample latestSensorSample;

RMSData latestRMS;
ActivityResult latestActivity;

EventCounters latestEventCounters;
EventDetectorStatus latestPiezoStatus;

CloudManagerStatus latestCloudStatus;

SystemState systemState = SystemState::STARTING;


// --------------------------------------------------
// Sampling diagnostics
// --------------------------------------------------

uint32_t nextSampleTimeUs = 0;

uint32_t totalSamples = 0;
uint32_t missedSampleDeadlines = 0;

uint32_t lastSampleTimestampUs = 0;

float measuredSampleRateHz = 0.0f;


// --------------------------------------------------
// Utility
// --------------------------------------------------

void updateMeasuredSampleRate(
    uint32_t currentTimestampUs
) {
    if (lastSampleTimestampUs != 0) {
        const uint32_t deltaUs =
            currentTimestampUs - lastSampleTimestampUs;

        if (deltaUs > 0) {
            measuredSampleRateHz =
                1000000.0f / (float)deltaUs;
        }
    }

    lastSampleTimestampUs = currentTimestampUs;
}


void updateDisplay() {
    DisplayData displayData;

    displayData.systemState = systemState;
    displayData.activity = latestActivity;
    displayData.rms = latestRMS;
    displayData.eventCounters = latestEventCounters;
    displayData.cloudStatus = latestCloudStatus;

    oledDisplay.update(displayData);
}


void updateCloudSnapshot() {
    AMMAData cloudSnapshot;

    cloudSnapshot.sensorSample = latestSensorSample;
    cloudSnapshot.activity = latestActivity;
    cloudSnapshot.piezoStatus = latestPiezoStatus;
    cloudSnapshot.eventCounters = latestEventCounters;

    cloudManager.queueData(cloudSnapshot);
}


// --------------------------------------------------
// Setup
// --------------------------------------------------

void setup() {
    Serial.begin(cfg::SERIAL_BAUD_RATE);

    delay(300);

    Serial.println();
    Serial.println("================================");
    Serial.println(" AMMA V6 - Maternal Monitoring");
    Serial.println("================================");

    systemState = SystemState::INITIALIZING;

    // SensorManager initializes the I2C bus.
    const bool sensorsReady =
        sensorManager.begin();

    // OLED is initialized after Wire.
    const bool oledReady =
        oledDisplay.begin();

    if (oledReady) {
        oledDisplay.showStartup(
            "Sensor initialization"
        );
    }

    signalProcessor.reset();
    activityClassifier.reset();
    piezoDetector.reset();

    cloudManager.begin();

    if (sensorsReady) {
        systemState = SystemState::RUNNING;

        Serial.println(
            "[SYSTEM] Required sensors initialized"
        );
    } else {
        systemState = SystemState::DEGRADED;

        Serial.println(
            "[SYSTEM] One or more sensors failed"
        );
    }

    if (oledReady) {
        oledDisplay.showStartup(
            "AMMA V6 Ready"
        );
    }

    nextSampleTimeUs = micros();
}


// --------------------------------------------------
// Main loop
// --------------------------------------------------

void loop() {
    const uint32_t nowUs = micros();

    // ----------------------------------------------
    // Scheduled sensor acquisition
    // ----------------------------------------------

    if ((int32_t)(nowUs - nextSampleTimeUs) >= 0) {

        nextSampleTimeUs +=
            cfg::SAMPLE_PERIOD_US;

        // Detect a missed sampling deadline.
        const uint32_t currentUs = micros();

        if ((int32_t)(
                currentUs - nextSampleTimeUs
            ) >= 0) {

            missedSampleDeadlines++;
        }

        const bool sensorReadOK =
            sensorManager.readSensors(
                latestSensorSample
            );

        totalSamples++;

        updateMeasuredSampleRate(
            latestSensorSample.timestampUs
        );

        // ------------------------------------------
        // IMU signal processing
        // ------------------------------------------

        if (latestSensorSample.imu.status ==
            SensorStatus::OK) {

            signalProcessor.processIMU(
                latestSensorSample.imu
            );

            latestRMS =
                signalProcessor.getRMS();

            latestActivity =
                activityClassifier.classify(
                    latestRMS,
                    latestSensorSample.imu
                );
        }

        // ------------------------------------------
        // Piezo event detection
        // ------------------------------------------

        piezoDetector.process(
            latestSensorSample.piezo
        );

        latestEventCounters =
            piezoDetector.getCounters();

        latestPiezoStatus =
            piezoDetector.getStatus();

        // ------------------------------------------
        // Serial diagnostics
        // ------------------------------------------

        if (cfg::SERIAL_DIAGNOSTICS_ENABLED) {
            Serial.print("[SAMPLE] ");

            Serial.print("N=");
            Serial.print(totalSamples);

            Serial.print(" Rate=");
            Serial.print(measuredSampleRateHz, 1);

            Serial.print("Hz Missed=");
            Serial.print(missedSampleDeadlines);

            Serial.print(" AccRMS=");
            Serial.print(latestRMS.accRMS, 3);

            Serial.print(" GyroRMS=");
            Serial.print(latestRMS.gyroRMS, 3);

            Serial.print(" L=");
            Serial.print(latestEventCounters.left);

            Serial.print(" R=");
            Serial.print(latestEventCounters.right);

            Serial.print(" Combined=");
            Serial.println(
                latestEventCounters.combined
            );
        }

        // Keep the latest snapshot ready for cloud use.
        updateCloudSnapshot();

        // Record acquisition result for diagnostics.
        if (!sensorReadOK) {
            if (systemState == SystemState::RUNNING) {
                systemState = SystemState::DEGRADED;
            }
        }
    }

    // ----------------------------------------------
    // OLED refresh
    // ----------------------------------------------

    updateDisplay();

    // ----------------------------------------------
    // Cloud manager
    // ----------------------------------------------

    // WARNING:
    // cloudManager.update() currently performs
    // synchronous HTTP requests. It can block this
    // loop and interrupt the intended sampling rate.
    //
    // Do not treat V6 sampling performance as validated
    // until cloud transmission is moved to a dedicated
    // worker task with safe data synchronization.
    cloudManager.update();

    latestCloudStatus =
        cloudManager.getStatus();

    // ----------------------------------------------
    // Cooperative scheduling
    // ----------------------------------------------

    // Avoid a busy-spin when the next sample is not due.
    if ((int32_t)(
            micros() - nextSampleTimeUs
        ) < 0) {
        delayMicroseconds(100);
    }
}
