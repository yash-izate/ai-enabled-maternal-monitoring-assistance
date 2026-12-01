# AMMA Proto 4 V5 firmware package

## Included
- `AMMA_Proto4_V5.ino` — integrated ESP32-S3 sensor, OLED, activity, piezo-event, and ThingSpeak firmware
- `activity_classifier.h` — hardware-independent trial-tuned activity classifier

## Hardware / wiring
- ESP32-S3
- I2C SDA GPIO 8, SCL GPIO 9
- ADS1115 address `0x48`; left piezo A1, right piezo A0
- MPU6050 address `0x68`
- SSD1306 128x64 OLED address `0x3C`

## Arduino libraries
Install through Library Manager:
- Adafruit ADS1X15
- Adafruit MPU6050
- Adafruit Unified Sensor
- Adafruit GFX Library
- Adafruit SSD1306

Use ESP32 board package and an ESP32-S3 board profile. Serial Monitor: **115200 baud**. If using native USB, enable USB CDC On Boot and select the correct port.

## Before upload
Edit the Wi-Fi SSID/password and both ThingSpeak write keys at the top of the `.ino`. The firmware intentionally contains placeholders; no credentials are included.

ThingSpeak mapping:
- Channel 1: field1 left piezo raw counts; field2 right piezo raw counts; fields3–5 accel XYZ (m/s²); fields6–8 gyro XYZ (rad/s).
- Channel 2: field1 activity code (0 unknown, 1 sitting, 2 standing, 3 walking, 4 lying, 5 sit/stand, 6 moving); field2 maternal-motion flag; field3 left event flag; field4 right event flag; field5 combined event flag; field6 cumulative combined event count.

Each channel is scheduled at 20-second intervals, staggered by 10 seconds. ThingSpeak updates must respect the account/channel rate limit.

## OLED / Serial
OLED lines show Wi-Fi and channel upload status, activity, PL/PR raw values, ACC XYZ, GYR XYZ, LE/RE and cumulative CE, sample count/missed slots, and latest entry IDs.

Serial CSV includes time, activity, raw sensor values, event flags/count, cloud status, and missed sample slots. `#EVENT` and `#UPLOAD` diagnostic lines are also printed.

## Engineering caveats
- The activity thresholds are trial-tuned from a small number of recordings and are orientation-dependent. “LYING” is posture, not sleep detection.
- Piezo detector threshold (`2500 counts`) and baseline coefficient are provisional bench settings. Validate using marked stationary/tap trials before relying on event counts.
- `CE` currently counts channel trigger events; simultaneous bilateral responses may be counted separately. Use marked data to tune a cross-channel merge window before treating CE as unique physical impacts.
- The ADS1115 is configured at 860 SPS. Two multiplexed conversions, MPU reads, display refresh, Serial output, and synchronous HTTPS uploads mean the nominal 100 Hz sampling target may not be maintained continuously. Check `missed_slots` and timestamps.
- The HTTPS prototype uses `WiFiClientSecure.setInsecure()`, which disables TLS certificate verification. Do not use this in production.
- This is a research prototype, not a medical device and does not establish fetal movement or fetal well-being.
