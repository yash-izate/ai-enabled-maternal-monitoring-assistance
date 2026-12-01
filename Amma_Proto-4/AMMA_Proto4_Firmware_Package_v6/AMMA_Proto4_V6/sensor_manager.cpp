
#include "sensor_manager.h"

#include <Wire.h>
#include <Adafruit_ADS1X15.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>

#include "config.h"

namespace amma {

namespace {

// Hardware driver instances
Adafruit_ADS1115 ads;
Adafruit_MPU6050 mpu;

// ADS1115 single-ended readings approach positive full-scale.
// These limits are diagnostic guards, not calibrated sensor limits.
constexpr int16_t ADC_HIGH_RAIL_GUARD = 32700;
constexpr int16_t ADC_LOW_RAIL_GUARD  = 100;

bool adsInitialized = false;
bool mpuInitialized = false;

SensorStatus classifyADCReading(int16_t value) {
    if (value >= ADC_HIGH_RAIL_GUARD ||
        value <= ADC_LOW_RAIL_GUARD) {
        return SensorStatus::SATURATED;
    }

    return SensorStatus::OK;
}

} // anonymous namespace


bool SensorManager::begin() {
    initialized = false;

    imuStatus = SensorStatus::NOT_INITIALIZED;
    leftPiezoStatus = SensorStatus::NOT_INITIALIZED;
    rightPiezoStatus = SensorStatus::NOT_INITIALIZED;

    adsInitialized = false;
    mpuInitialized = false;

    // Initialize I2C using the ESP32-S3 pin configuration.
    Wire.begin(
        cfg::I2C_SDA_PIN,
        cfg::I2C_SCL_PIN
    );

    Wire.setClock(cfg::I2C_CLOCK_HZ);

    initialized = true;

    const bool adsOK = initializeADS1115();
    const bool imuOK = initializeMPU6050();

    // Allow the system to operate in degraded mode if one
    // sensor subsystem initializes while the other fails.
    return adsOK && imuOK;
}


bool SensorManager::initializeADS1115() {
    adsInitialized = ads.begin(cfg::ADS1115_ADDRESS, &Wire);

    if (!adsInitialized) {
        leftPiezoStatus = SensorStatus::DISCONNECTED;
        rightPiezoStatus = SensorStatus::DISCONNECTED;

        Serial.println(
            "[SENSOR] ADS1115 initialization failed"
        );

        return false;
    }

    ads.setGain(GAIN_ONE);
    ads.setDataRate(RATE_ADS1115_860SPS);

    leftPiezoStatus = SensorStatus::OK;
    rightPiezoStatus = SensorStatus::OK;

    Serial.println(
        "[SENSOR] ADS1115 initialized"
    );

    return true;
}


bool SensorManager::initializeMPU6050() {
    mpuInitialized = mpu.begin(
        cfg::MPU6050_ADDRESS,
        &Wire
    );

    if (!mpuInitialized) {
        imuStatus = SensorStatus::DISCONNECTED;

        Serial.println(
            "[SENSOR] MPU6050 initialization failed"
        );

        return false;
    }

    // Configure measurement ranges.
    // These are acquisition settings, not activity thresholds.
    mpu.setAccelerometerRange(
        MPU6050_RANGE_4_G
    );

    mpu.setGyroRange(
        MPU6050_RANGE_500_DEG
    );

    mpu.setFilterBandwidth(
        MPU6050_BAND_21_HZ
    );

    imuStatus = SensorStatus::OK;

    Serial.println(
        "[SENSOR] MPU6050 initialized"
    );

    return true;
}


bool SensorManager::readIMU(IMUSample& sample) {
    sample.timestampUs = micros();

    if (!initialized || !mpuInitialized) {
        sample.status = SensorStatus::DISCONNECTED;
        imuStatus = sample.status;
        return false;
    }

    sensors_event_t accelEvent;
    sensors_event_t gyroEvent;
    sensors_event_t temperatureEvent;

    // Adafruit_MPU6050::getEvent() returns void.
    mpu.getEvent(
        &accelEvent,
        &gyroEvent,
        &temperatureEvent
    );

    sample.accel.x = accelEvent.acceleration.x;
    sample.accel.y = accelEvent.acceleration.y;
    sample.accel.z = accelEvent.acceleration.z;

    sample.gyro.x = gyroEvent.gyro.x;
    sample.gyro.y = gyroEvent.gyro.y;
    sample.gyro.z = gyroEvent.gyro.z;

    // Basic finite-value validation.
    const bool valuesValid =
        isfinite(sample.accel.x) &&
        isfinite(sample.accel.y) &&
        isfinite(sample.accel.z) &&
        isfinite(sample.gyro.x) &&
        isfinite(sample.gyro.y) &&
        isfinite(sample.gyro.z);

    if (!valuesValid) {
        sample.status = SensorStatus::INVALID_DATA;
        imuStatus = sample.status;
        return false;
    }

    sample.status = SensorStatus::OK;
    imuStatus = sample.status;

    return true;
}


bool SensorManager::readPiezo(PiezoSample& sample) {
    sample.timestampUs = micros();

    if (!initialized || !adsInitialized) {
        sample.leftStatus = SensorStatus::DISCONNECTED;
        sample.rightStatus = SensorStatus::DISCONNECTED;

        leftPiezoStatus = sample.leftStatus;
        rightPiezoStatus = sample.rightStatus;

        return false;
    }

    // Read each ADS1115 channel independently.
    // The ADS1115 is multiplexed; these readings are sequential,
    // not simultaneous.
    const int16_t leftRaw = ads.readADC_SingleEnded(
        cfg::ADS1115_LEFT_CHANNEL
    );

    const int16_t rightRaw = ads.readADC_SingleEnded(
        cfg::ADS1115_RIGHT_CHANNEL
    );

    sample.leftRaw = leftRaw;
    sample.rightRaw = rightRaw;

    sample.leftStatus = classifyADCReading(leftRaw);
    sample.rightStatus = classifyADCReading(rightRaw);

    leftPiezoStatus = sample.leftStatus;
    rightPiezoStatus = sample.rightStatus;

    const bool leftValid =
        sample.leftStatus == SensorStatus::OK;

    const bool rightValid =
        sample.rightStatus == SensorStatus::OK;

    // A saturated channel is reported through its own status.
    // The other channel may still be usable.
    return leftValid || rightValid;
}


bool SensorManager::readSensors(SensorSample& sample) {
    const bool imuOK = readIMU(sample.imu);
    const bool piezoOK = readPiezo(sample.piezo);

    sample.timestampUs = micros();

    // True means at least one subsystem supplied valid data.
    // Inspect individual statuses for channel-level validity.
    return imuOK || piezoOK;
}


SensorStatus SensorManager::getIMUStatus() const {
    return imuStatus;
}


SensorStatus SensorManager::getLeftPiezoStatus() const {
    return leftPiezoStatus;
}


SensorStatus SensorManager::getRightPiezoStatus() const {
    return rightPiezoStatus;
}


bool SensorManager::isInitialized() const {
    return initialized;
}

} // namespace amma
