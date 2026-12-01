
#ifndef AMMA_V6_CONFIG_H
#define AMMA_V6_CONFIG_H

/*
 * AMMA V6
 * AI-Enabled Maternal Monitoring Assistance
 *
 * Central hardware and firmware configuration.
 * Keep hardware constants here rather than
 * scattering them throughout the firmware.
 */

namespace amma {
namespace cfg {

// =====================================================
// SYSTEM
// =====================================================

constexpr char DEVICE_NAME[] = "AMMA_V6";

constexpr uint32_t SERIAL_BAUD_RATE = 115200;


// =====================================================
// I2C CONFIGURATION
// =====================================================

// Existing AMMA prototype wiring
constexpr uint8_t I2C_SDA_PIN = 8;
constexpr uint8_t I2C_SCL_PIN = 9;

constexpr uint32_t I2C_CLOCK_HZ = 400000;


// =====================================================
// ADS1115 - PIEZO ADC
// =====================================================

constexpr uint8_t ADS1115_ADDRESS = 0x48;

// Existing sensor channel assignment
constexpr uint8_t PIEZO_LEFT_CHANNEL  = 1;  // A1
constexpr uint8_t PIEZO_RIGHT_CHANNEL = 0;  // A0

/*
 * ADS1115 gain:
 *
 * GAIN_ONE = +/- 4.096 V full scale
 *
 * This is the current prototype setting.
 * Actual analog input voltage must remain
 * within the ADC supply/input limits.
 */

constexpr float ADS1115_FULL_SCALE_VOLTS = 4.096f;

// Nominal ADS1115 conversion capability.
// This is not a guaranteed per-channel sample rate.
constexpr uint16_t ADS1115_DATA_RATE_SPS = 860;


// =====================================================
// MPU6050 - MATERNAL MOTION SENSOR
// =====================================================

constexpr uint8_t MPU6050_ADDRESS = 0x68;


// =====================================================
// SSD1306 OLED
// =====================================================

constexpr uint8_t OLED_I2C_ADDRESS = 0x3C;

constexpr uint16_t OLED_WIDTH  = 128;
constexpr uint16_t OLED_HEIGHT = 64;


// =====================================================
// SENSOR ACQUISITION
// =====================================================

/*
 * Target acquisition period:
 * 10 ms = nominal 100 Hz
 *
 * Actual sampling frequency must be measured
 * from timestamps during runtime.
 */

constexpr uint32_t SENSOR_SAMPLE_PERIOD_US = 10000UL;

constexpr uint32_t SENSOR_SAMPLE_PERIOD_MS = 10UL;


// =====================================================
// SIGNAL PROCESSING
// =====================================================

// 100 samples at nominal 100 Hz = 1 second
constexpr uint16_t RMS_WINDOW_SAMPLES = 100;

// Activity classification window
constexpr uint16_t ACTIVITY_WINDOW_SAMPLES = 100;

// Classification update interval
constexpr uint16_t ACTIVITY_HOP_SAMPLES = 50;


// =====================================================
// PIEZO EVENT DETECTION
// =====================================================

/*
 * Thresholds will be calibrated from controlled
 * recordings in the event-detector module.
 *
 * Do not treat these values as clinically
 * validated fetal-movement thresholds.
 */

constexpr uint16_t PIEZO_THRESHOLD_COUNTS = 2500;

// Minimum time between repeated detections
// on the same sensor.
constexpr uint16_t PIEZO_REFRACTORY_MS = 150;


// Merge interval for correlated left/right events.
// Prevents one physical event from being counted
// twice in the combined event count.

constexpr uint16_t EVENT_MERGE_WINDOW_MS = 100;


// =====================================================
// OLED UPDATE
// =====================================================

constexpr uint32_t OLED_UPDATE_PERIOD_MS = 250;


// =====================================================
// THINGSPEAK CLOUD
// =====================================================

/*
 * Credentials and channel IDs will be placed
 * in a separate secrets/configuration file.
 *
 * Do not commit API write keys to public
 * repositories or share them in screenshots.
 */

// Minimum interval between channel updates
constexpr uint32_t THINGSPEAK_UPLOAD_INTERVAL_MS = 20000UL;


// =====================================================
// STARTUP DISPLAY
// =====================================================

constexpr uint32_t STARTUP_SCREEN_TIMEOUT_MS = 20000UL;

constexpr uint32_t WIFI_CONNECTED_DISPLAY_MS = 1200UL;


// =====================================================
// DIAGNOSTICS
// =====================================================

constexpr bool ENABLE_SERIAL_DIAGNOSTICS = true;

constexpr bool ENABLE_SAMPLE_TIMING_DIAGNOSTICS = true;

}  // namespace cfg
}  // namespace amma

#endif  // AMMA_V6_CONFIG_H
