
#include "activity_classifier.h"

#include <math.h>

namespace amma {

ActivityClassifier::ActivityClassifier() {
    reset();
}


void ActivityClassifier::reset() {
    lastResult.state = ActivityState::UNKNOWN;
    lastResult.confidence = 0.0f;
    lastResult.timestampUs = 0;
    lastResult.valid = false;

    previousState = ActivityState::UNKNOWN;
    stateStartTimeUs = 0;
    lastClassificationTimeUs = 0;
}


ActivityState ActivityClassifier::estimatePosture(
    const IMUSample& imu
) const {
    const float ax = imu.accel.x;
    const float ay = imu.accel.y;
    const float az = imu.accel.z;

    const float magnitude = sqrtf(
        ax * ax + ay * ay + az * az
    );

    if (magnitude < 1.0f || magnitude > 20.0f) {
        return ActivityState::UNKNOWN;
    }

    // Dominant-axis orientation heuristic.
    // This depends on the physical orientation of the IMU
    // mounted on the maternal wearable.
    const float absX = fabsf(ax);
    const float absY = fabsf(ay);
    const float absZ = fabsf(az);

    const float largestHorizontal =
        (absX > absY) ? absX : absY;

    // Sensor Z axis approximately aligned with gravity:
    // interpreted as an upright orientation.
    if (absZ > largestHorizontal) {
        return ActivityState::STANDING;
    }

    // Sensor X or Y axis approximately aligned with gravity:
    // interpreted as a horizontal/lying orientation.
    return ActivityState::LYING;
}


ActivityState ActivityClassifier::estimateMotion(
    const RMSData& rms
) const {
    if (!rms.valid) {
        return ActivityState::UNKNOWN;
    }

    const float acc = rms.accRMS;
    const float gyro = rms.gyroRMS;

    if (!isfinite(acc) || !isfinite(gyro)) {
        return ActivityState::UNKNOWN;
    }

    // High dynamic motion: walking candidate.
    if (acc >= WALK_ACCEL_RMS_THRESHOLD &&
        gyro >= WALK_GYRO_RMS_THRESHOLD) {
        return ActivityState::WALKING;
    }

    // Moderate motion: transition candidate.
    if (acc >= STILL_ACCEL_RMS_THRESHOLD ||
        gyro >= STILL_GYRO_RMS_THRESHOLD) {
        return ActivityState::TRANSITION;
    }

    // Low motion: posture estimation is used.
    return ActivityState::UNKNOWN;
}


float ActivityClassifier::calculateConfidence(
    ActivityState estimated,
    const RMSData& rms
) const {
    if (!rms.valid ||
        estimated == ActivityState::UNKNOWN) {
        return 0.0f;
    }

    float confidence = 0.50f;

    if (estimated == ActivityState::WALKING) {
        const float accelRatio =
            rms.accRMS / WALK_ACCEL_RMS_THRESHOLD;

        const float gyroRatio =
            rms.gyroRMS / WALK_GYRO_RMS_THRESHOLD;

        confidence += 0.15f *
            ((accelRatio > 1.0f) ? 1.0f : accelRatio);

        confidence += 0.15f *
            ((gyroRatio > 1.0f) ? 1.0f : gyroRatio);
    }

    if (estimated == ActivityState::TRANSITION) {
        confidence = 0.55f;
    }

    if (confidence > 0.95f) {
        confidence = 0.95f;
    }

    if (confidence < 0.0f) {
        confidence = 0.0f;
    }

    return confidence;
}


ActivityResult ActivityClassifier::classify(
    const RMSData& rms,
    const IMUSample& imu
) {
    ActivityResult result;

    result.state = ActivityState::UNKNOWN;
    result.confidence = 0.0f;
    result.timestampUs = imu.timestampUs;
    result.valid = false;

    if (imu.status != SensorStatus::OK ||
        !rms.valid) {
        lastResult = result;
        return result;
    }

    ActivityState motionState =
        estimateMotion(rms);

    ActivityState estimatedState =
        ActivityState::UNKNOWN;

    if (motionState == ActivityState::WALKING ||
        motionState == ActivityState::TRANSITION) {
        estimatedState = motionState;
    } else {
        estimatedState = estimatePosture(imu);
    }

    if (estimatedState == ActivityState::UNKNOWN) {
        lastResult = result;
        return result;
    }

    // Track state changes for downstream diagnostics.
    if (estimatedState != previousState) {
        previousState = estimatedState;
        stateStartTimeUs = imu.timestampUs;
    }

    lastClassificationTimeUs = imu.timestampUs;

    result.state = estimatedState;
    result.confidence = calculateConfidence(
        estimatedState,
        rms
    );

    result.timestampUs = imu.timestampUs;
    result.valid = true;

    lastResult = result;

    return result;
}


ActivityResult ActivityClassifier::getLastResult() const {
    return lastResult;
}

} // namespace amma
