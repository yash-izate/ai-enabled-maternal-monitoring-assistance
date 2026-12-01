
#ifndef AMMA_V6_SENSOR_MANAGER_H
#define AMMA_V6_SENSOR_MANAGER_H

#include <Arduino.h>
#include "amma_types.h"

namespace amma {

class SensorManager {
public:

    // Initialize I2C and connected sensors.
    // Returns true if the required sensors initialize.
    bool begin();

    // Acquire the latest sensor readings.
    // Returns true when a valid acquisition is available.
    bool readSensors(SensorSample& sample);

    // Read only the IMU.
    bool readIMU(IMUSample& sample);

    // Read only the two piezo ADC channels.
    bool readPiezo(PiezoSample& sample);

    // Check current sensor connection/health status.
    SensorStatus getIMUStatus() const;

    SensorStatus getLeftPiezoStatus() const;

    SensorStatus getRightPiezoStatus() const;

    // Check whether initialization completed.
    bool isInitialized() const;

private:

    bool initialized = false;

    SensorStatus imuStatus =
        SensorStatus::NOT_INITIALIZED;

    SensorStatus leftPiezoStatus =
        SensorStatus::NOT_INITIALIZED;

    SensorStatus rightPiezoStatus =
        SensorStatus::NOT_INITIALIZED;

    // Internal sensor initialization.
    bool initializeADS1115();

    bool initializeMPU6050();

};

}  // namespace amma

#endif  // AMMA_V6_SENSOR_MANAGER_H
