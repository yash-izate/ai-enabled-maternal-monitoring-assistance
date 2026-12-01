
#ifndef AMMA_V6_TYPES_H
#define AMMA_V6_TYPES_H

#include <Arduino.h>

namespace amma {

// =====================================================
// SYSTEM STATUS
// =====================================================

enum class SystemState : uint8_t {
    STARTING,
    INITIALIZING,
    RUNNING,
    DEGRADED,
    ERROR
};


// =====================================================
// SENSOR STATUS
// =====================================================

enum class SensorStatus : uint8_t {
    NOT_INITIALIZED,
    OK,
    DISCONNECTED,
    INVALID_DATA,
    SATURATED,
    ERROR
};


// =====================================================
// MATERNAL ACTIVITY CLASSIFICATION
// =====================================================

enum class ActivityState : uint8_t {
    UNKNOWN,
    SITTING,
    STANDING,
    WALKING,
    LYING,
    TRANSITION
};


// =====================================================
// PIEZO SENSOR IDENTIFICATION
// =====================================================

enum class PiezoSide : uint8_t {
    LEFT,
    RIGHT
};


// =====================================================
// THINGSPEAK UPLOAD STATUS
// =====================================================

enum class CloudStatus : uint8_t {
    NOT_ATTEMPTED,
    UPLOAD_PENDING,
    SUCCESS,
    NO_WIFI,
    HTTP_ERROR,
    CLIENT_ERROR,
    TIMEOUT,
    REJECTED
};


// =====================================================
// ACCELEROMETER DATA
// =====================================================

struct AccelerometerData {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    // Unit: m/s^2
};


// =====================================================
// GYROSCOPE DATA
// =====================================================

struct GyroscopeData {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    // Unit: rad/s
};


// =====================================================
// IMU SAMPLE
// =====================================================

struct IMUSample {
    uint32_t timestampUs = 0;

    AccelerometerData acceleration;
    GyroscopeData angularVelocity;

    SensorStatus status = SensorStatus::NOT_INITIALIZED;
};


// =====================================================
// PIEZO SAMPLE
// =====================================================

struct PiezoSample {
    uint32_t timestampUs = 0;

    int16_t leftRaw = 0;
    int16_t rightRaw = 0;

    SensorStatus leftStatus = SensorStatus::NOT_INITIALIZED;
    SensorStatus rightStatus = SensorStatus::NOT_INITIALIZED;
};


// =====================================================
// COMBINED SENSOR SAMPLE
// =====================================================

struct SensorSample {
    uint32_t timestampUs = 0;

    IMUSample imu;
    PiezoSample piezo;
};


// =====================================================
// RMS RESULTS
// =====================================================

struct RMSData {
    float accelerationRMS = 0.0f;
    float gyroscopeRMS = 0.0f;

    /*
     * accelerationRMS:
     * Vector RMS magnitude, m/s^2
     *
     * gyroscopeRMS:
     * Vector RMS magnitude, rad/s
     *
     * The signal processor will define whether
     * acceleration RMS includes gravity or uses
     * gravity-removed dynamic acceleration.
     */

    bool valid = false;

    uint16_t sampleCount = 0;

    uint32_t timestampUs = 0;
};


// =====================================================
// ACTIVITY CLASSIFICATION RESULT
// =====================================================

struct ActivityResult {
    ActivityState state = ActivityState::UNKNOWN;

    float confidence = 0.0f;

    uint32_t timestampUs = 0;

    bool valid = false;
};


// =====================================================
// PIEZO EVENT
// =====================================================

struct PiezoEvent {
    PiezoSide side = PiezoSide::LEFT;

    uint32_t timestampUs = 0;

    int16_t peakAmplitude = 0;

    bool valid = false;
};


// =====================================================
// EVENT COUNTERS
// =====================================================

struct EventCounters {
    uint32_t leftEvents = 0;
    uint32_t rightEvents = 0;

    /*
     * Combined count represents merged physical
     * event candidates, not the sum of both
     * sensor counters.
     */

    uint32_t combinedEvents = 0;
};


// =====================================================
// EVENT DETECTOR STATUS
// =====================================================

struct EventDetectorStatus {
    bool leftSignalValid = false;
    bool rightSignalValid = false;

    bool leftSaturated = false;
    bool rightSaturated = false;

    bool leftEventDetected = false;
    bool rightEventDetected = false;

    uint32_t timestampUs = 0;
};


// =====================================================
// CLOUD CHANNEL STATUS
// =====================================================

struct CloudChannelStatus {
    CloudStatus status = CloudStatus::NOT_ATTEMPTED;

    int httpCode = 0;

    /*
     * ThingSpeak write response:
     * Positive entry ID generally indicates
     * successful channel update.
     *
     * Zero or an error response indicates
     * the update was not accepted.
     */

    long responseEntryId = 0;

    uint32_t lastAttemptMs = 0;
    uint32_t lastSuccessMs = 0;
};


// =====================================================
// CLOUD STATUS FOR BOTH CHANNELS
// =====================================================

struct CloudManagerStatus {
    CloudChannelStatus channel1;
    CloudChannelStatus channel2;

    bool wifiConnected = false;
};


// =====================================================
// SYSTEM DIAGNOSTICS
// =====================================================

struct SystemDiagnostics {
    uint32_t totalSamples = 0;

    uint32_t missedSampleDeadlines = 0;

    uint32_t invalidIMUSamples = 0;

    uint32_t invalidPiezoSamples = 0;

    uint32_t leftSaturationCount = 0;

    uint32_t rightSaturationCount = 0;

    float measuredSampleRateHz = 0.0f;

    uint32_t lastSampleTimestampUs = 0;
};


// =====================================================
// COMPLETE DISPLAY DATA
// =====================================================

struct DisplayData {
    SystemState systemState = SystemState::STARTING;

    SensorStatus imuStatus = SensorStatus::NOT_INITIALIZED;

    SensorStatus leftPiezoStatus = SensorStatus::NOT_INITIALIZED;

    SensorStatus rightPiezoStatus = SensorStatus::NOT_INITIALIZED;

    ActivityResult activity;

    RMSData rms;

    EventCounters events;

    CloudManagerStatus cloud;

    uint32_t uptimeSeconds = 0;
};


// =====================================================
// COMPLETE SYSTEM DATA
// =====================================================

struct AMMAData {
    SensorSample latestSample;

    RMSData rms;

    ActivityResult activity;

    EventCounters events;

    EventDetectorStatus eventStatus;

    CloudManagerStatus cloud;

    SystemDiagnostics diagnostics;

    SystemState systemState = SystemState::STARTING;
};

}  // namespace amma

#endif  // AMMA_V6_TYPES_H
