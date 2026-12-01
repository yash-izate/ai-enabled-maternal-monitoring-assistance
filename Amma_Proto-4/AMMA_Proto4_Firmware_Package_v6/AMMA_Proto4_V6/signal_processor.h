
#ifndef AMMA_V6_SIGNAL_PROCESSOR_H
#define AMMA_V6_SIGNAL_PROCESSOR_H

#include <Arduino.h>
#include "amma_types.h"

namespace amma {

class SignalProcessor {
public:
    SignalProcessor();

    // Clear all rolling-window and accumulated state.
    void reset();

    // Process one IMU sample.
    // Returns true when the sample is accepted.
    bool processIMU(const IMUSample& sample);

    // Retrieve the latest RMS measurements.
    RMSData getRMS() const;

    // Check whether the RMS window contains enough valid samples.
    bool isRMSReady() const;

private:
    static constexpr uint16_t WINDOW_SIZE = 100;

    float accelXBuffer[WINDOW_SIZE];
    float accelYBuffer[WINDOW_SIZE];
    float accelZBuffer[WINDOW_SIZE];

    float gyroXBuffer[WINDOW_SIZE];
    float gyroYBuffer[WINDOW_SIZE];
    float gyroZBuffer[WINDOW_SIZE];

    uint16_t bufferIndex;
    uint16_t sampleCount;

    uint32_t lastSampleTimestampUs;

    float accelMeanX;
    float accelMeanY;
    float accelMeanZ;

    float gyroMeanX;
    float gyroMeanY;
    float gyroMeanZ;

    RMSData latestRMS;

    void calculateRMS();

    float calculateVectorRMS(
        const float* xBuffer,
        const float* yBuffer,
        const float* zBuffer,
        uint16_t count
    ) const;
};

} // namespace amma

#endif
