
#ifndef AMMA_V6_ACTIVITY_CLASSIFIER_H
#define AMMA_V6_ACTIVITY_CLASSIFIER_H

#include <Arduino.h>
#include "amma_types.h"

namespace amma {

class ActivityClassifier {
public:
    ActivityClassifier();

    void reset();

    // Process the latest RMS data and IMU sample.
    // Returns a valid result when enough data is available.
    ActivityResult classify(
        const RMSData& rms,
        const IMUSample& imu
    );

    ActivityResult getLastResult() const;

private:
    ActivityResult lastResult;

    ActivityState previousState;
    uint32_t stateStartTimeUs;
    uint32_t lastClassificationTimeUs;

    // Thresholds are provisional and require validation
    // using labelled recordings from the actual device.
    static constexpr float WALK_ACCEL_RMS_THRESHOLD = 0.80f;
    static constexpr float WALK_GYRO_RMS_THRESHOLD  = 0.18f;
    static constexpr float STILL_ACCEL_RMS_THRESHOLD = 0.18f;
    static constexpr float STILL_GYRO_RMS_THRESHOLD  = 0.08f;

    static constexpr float POSTURE_TILT_THRESHOLD_RAD = 0.65f;

    ActivityState estimatePosture(
        const IMUSample& imu
    ) const;

    ActivityState estimateMotion(
        const RMSData& rms
    ) const;

    float calculateConfidence(
        ActivityState estimated,
        const RMSData& rms
    ) const;
};

} // namespace amma

#endif
