
#include "signal_processor.h"

#include <math.h>

namespace amma {

SignalProcessor::SignalProcessor()
    : bufferIndex(0),
      sampleCount(0),
      lastSampleTimestampUs(0),
      accelMeanX(0.0f),
      accelMeanY(0.0f),
      accelMeanZ(0.0f),
      gyroMeanX(0.0f),
      gyroMeanY(0.0f),
      gyroMeanZ(0.0f) {

    reset();
}


void SignalProcessor::reset() {
    bufferIndex = 0;
    sampleCount = 0;
    lastSampleTimestampUs = 0;

    accelMeanX = 0.0f;
    accelMeanY = 0.0f;
    accelMeanZ = 0.0f;

    gyroMeanX = 0.0f;
    gyroMeanY = 0.0f;
    gyroMeanZ = 0.0f;

    latestRMS.accRMS = 0.0f;
    latestRMS.gyroRMS = 0.0f;
    latestRMS.valid = false;
    latestRMS.sampleCount = 0;
    latestRMS.timestampUs = 0;

    for (uint16_t i = 0; i < WINDOW_SIZE; i++) {
        accelXBuffer[i] = 0.0f;
        accelYBuffer[i] = 0.0f;
        accelZBuffer[i] = 0.0f;

        gyroXBuffer[i] = 0.0f;
        gyroYBuffer[i] = 0.0f;
        gyroZBuffer[i] = 0.0f;
    }
}


bool SignalProcessor::processIMU(
    const IMUSample& sample
) {
    if (sample.status != SensorStatus::OK) {
        return false;
    }

    const float ax = sample.accel.x;
    const float ay = sample.accel.y;
    const float az = sample.accel.z;

    const float gx = sample.gyro.x;
    const float gy = sample.gyro.y;
    const float gz = sample.gyro.z;

    // Reject invalid numerical values.
    if (!isfinite(ax) || !isfinite(ay) || !isfinite(az) ||
        !isfinite(gx) || !isfinite(gy) || !isfinite(gz)) {
        return false;
    }

    // Store the newest sample in the circular buffer.
    accelXBuffer[bufferIndex] = ax;
    accelYBuffer[bufferIndex] = ay;
    accelZBuffer[bufferIndex] = az;

    gyroXBuffer[bufferIndex] = gx;
    gyroYBuffer[bufferIndex] = gy;
    gyroZBuffer[bufferIndex] = gz;

    bufferIndex++;

    if (bufferIndex >= WINDOW_SIZE) {
        bufferIndex = 0;
    }

    if (sampleCount < WINDOW_SIZE) {
        sampleCount++;
    }

    lastSampleTimestampUs = sample.timestampUs;

    calculateRMS();

    return true;
}


void SignalProcessor::calculateRMS() {
    if (sampleCount == 0) {
        latestRMS.valid = false;
        return;
    }

    // Calculate the mean of each axis over the current window.
    float sumAX = 0.0f;
    float sumAY = 0.0f;
    float sumAZ = 0.0f;

    float sumGX = 0.0f;
    float sumGY = 0.0f;
    float sumGZ = 0.0f;

    for (uint16_t i = 0; i < sampleCount; i++) {
        sumAX += accelXBuffer[i];
        sumAY += accelYBuffer[i];
        sumAZ += accelZBuffer[i];

        sumGX += gyroXBuffer[i];
        sumGY += gyroYBuffer[i];
        sumGZ += gyroZBuffer[i];
    }

    const float divisor = (float)sampleCount;

    accelMeanX = sumAX / divisor;
    accelMeanY = sumAY / divisor;
    accelMeanZ = sumAZ / divisor;

    gyroMeanX = sumGX / divisor;
    gyroMeanY = sumGY / divisor;
    gyroMeanZ = sumGZ / divisor;

    // Dynamic acceleration RMS:
    // subtract the window mean to remove gravity/static offset.
    float accelSquaredSum = 0.0f;

    for (uint16_t i = 0; i < sampleCount; i++) {
        const float dx = accelXBuffer[i] - accelMeanX;
        const float dy = accelYBuffer[i] - accelMeanY;
        const float dz = accelZBuffer[i] - accelMeanZ;

        accelSquaredSum +=
            (dx * dx) +
            (dy * dy) +
            (dz * dz);
    }

    // Gyroscope RMS after removing the window mean.
    float gyroSquaredSum = 0.0f;

    for (uint16_t i = 0; i < sampleCount; i++) {
        const float dx = gyroXBuffer[i] - gyroMeanX;
        const float dy = gyroYBuffer[i] - gyroMeanY;
        const float dz = gyroZBuffer[i] - gyroMeanZ;

        gyroSquaredSum +=
            (dx * dx) +
            (dy * dy) +
            (dz * dz);
    }

    latestRMS.accRMS = sqrtf(
        accelSquaredSum / divisor
    );

    latestRMS.gyroRMS = sqrtf(
        gyroSquaredSum / divisor
    );

    latestRMS.sampleCount = sampleCount;
    latestRMS.timestampUs = lastSampleTimestampUs;

    latestRMS.valid =
        (sampleCount >= WINDOW_SIZE);
}


float SignalProcessor::calculateVectorRMS(
    const float* xBuffer,
    const float* yBuffer,
    const float* zBuffer,
    uint16_t count
) const {
    if (count == 0) {
        return 0.0f;
    }

    float sumX = 0.0f;
    float sumY = 0.0f;
    float sumZ = 0.0f;

    for (uint16_t i = 0; i < count; i++) {
        sumX += xBuffer[i];
        sumY += yBuffer[i];
        sumZ += zBuffer[i];
    }

    const float meanX = sumX / count;
    const float meanY = sumY / count;
    const float meanZ = sumZ / count;

    float squaredSum = 0.0f;

    for (uint16_t i = 0; i < count; i++) {
        const float dx = xBuffer[i] - meanX;
        const float dy = yBuffer[i] - meanY;
        const float dz = zBuffer[i] - meanZ;

        squaredSum +=
            (dx * dx) +
            (dy * dy) +
            (dz * dz);
    }

    return sqrtf(squaredSum / count);
}


RMSData SignalProcessor::getRMS() const {
    return latestRMS;
}


bool SignalProcessor::isRMSReady() const {
    return sampleCount >= WINDOW_SIZE;
}

} // namespace amma
