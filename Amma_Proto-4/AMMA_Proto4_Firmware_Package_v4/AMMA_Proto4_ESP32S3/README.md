# AMMA Prototype 4 firmware package

## Source files
- `AMMA_Proto4_ESP32S3.ino` — integrated sensor acquisition, activity classifier, preliminary piezo event candidate logic, OLED, serial CSV, and two ThingSpeak channels.
- `activity_classifier.h` — the user's reviewed Prototype 3 classifier header, retained as a separate hardware-independent module.
- `secrets.h.example` — local Wi-Fi/API-key/TLS trust-anchor configuration template.
- `amma_proto4_serial_logger.py` — serial capture tool matching this firmware's 18-column output.

## Pin/configuration inherited from the reviewed Proto 3 logger
- ESP32-S3
- I2C SDA 8 / SCL 9
- MPU6050 0x68
- ADS1115 0x48: left piezo A1, right piezo A0
- SSD1306 0x3C

Confirm wiring on the actual Prototype 4 build before powering it.

## ThingSpeak mapping
Channel 1 ID 3465279:
1 left piezo raw ADS counts
2 right piezo raw ADS counts
3-5 acceleration X/Y/Z (m/s²)
6-8 gyro X/Y/Z (rad/s)

Channel 2 ID 3604886:
1 activity code (0 unknown, 1 sitting, 2 standing, 3 walking, 4 lying, 5 sit/stand, 6 moving)
2 maternal motion flag
3 left event flag (latched until successful cloud upload)
4 right event flag (latched until successful cloud upload)
5 combined event flag (latched)
6 cumulative combined event count

Channel 2 status also identifies NORMAL or BALLOON_TEST. Serial commands:
- `b`: balloon test mode
- `n`: normal mode
- `c`: reset event count
- `o`: toggle OLED (disable during high-rate timing tests if it causes jitter)
- `h`: help

## Serial Monitor / ESP32-S3 USB settings
- Set Serial Monitor to **460800 baud**.
- For native ESP32-S3 USB, set Arduino Tools: **USB CDC On Boot = Enabled** and select the correct USB/CDC port. For USB-to-UART, select its COM port and use 460800 baud.
- Expect `#SERIAL_ONLINE`, `#READY`, CSV rows, and `#WIFI_WAIT` / `#WIFI_OK`. OLED updates confirm the main loop is running, not that USB CDC is configured.

## Setup
1. Arduino IDE: select ESP32-S3 Dev Module (or your actual board profile).
2. Install Adafruit MPU6050, Adafruit Unified Sensor, Adafruit ADS1X15, Adafruit SSD1306, Adafruit GFX.
3. Copy `secrets.h.example` to `secrets.h`.
4. Regenerate the two ThingSpeak write keys previously exposed in screenshots, then insert the new keys into secrets.h.
5. Insert a verified root CA PEM for `api.thingspeak.com` in secrets.h. The sketch compiles with the template, but TLS writes will fail until the placeholder is replaced with a valid trusted certificate. TLS verification is enabled; this firmware intentionally does not disable certificate validation.
6. Put `activity_classifier.h` and `secrets.h` beside the `.ino`.
7. Confirm `secrets.h` contains a real 2.4 GHz Wi-Fi SSID/password, regenerated API keys, and a valid trusted root CA PEM—not example placeholders.
8. Wi-Fi can connect without the certificate, but HTTPS ThingSpeak writes fail if the CA is blank/placeholder/invalid. Serial reports `#TS_FAIL`; OLED shows `TS:WAIT`, `TS:PART`, `TS:OK`, or `TS:ERR`.
9. ESP32-S3 requires 2.4 GHz Wi-Fi; 5 GHz-only or captive-portal networks are unsuitable.
7. Compile/upload and inspect serial diagnostics.

## OLED layout
The display now shows Wi-Fi and ThingSpeak status, activity, left/right piezo counts, acceleration, gyroscope, and event count/flags. The project/mode banner is removed.

## Engineering caveats / first test plan
- The ADS1115 is configured for 860 SPS total conversion rate. Its two multiplexed channels plus MPU and OLED operations may prevent exact 100 Hz sample sets. Check the CSV `sample_interval_us` and `missed_periods`; do not claim 100 Hz until measured.
- The classifier expects the Proto-3 training orientation and 100 Hz input. Mounting/orientation changes can invalidate activity labels.
- Piezo event threshold `180 counts` and noise multiplier `6` are initial bench values only. Tune from quiet baseline and repeated balloon stimulus recordings. Verify no ADC saturation and safe piezo conditioning.
- `combined_event_flag` means a preliminary mechanical signal event candidate, not a fetal kick.
- Serial rows are high-rate local data. ThingSpeak uploads latest snapshots at 20-second intervals; cloud charts cannot preserve the waveform or precise event time.
- OLED refresh can introduce I2C timing jitter. Measure timing with OLED enabled and disabled. For formal signal characterization, disable OLED refresh if it causes unacceptable timing variation.
- The sensor task is independent of Wi-Fi upload task, but this is a prototype baseline, not yet verified by Arduino compilation or bench testing. Compile against your installed ESP32 core/library versions and report any compiler errors for correction.


## v3 cloud-response correction

This package uses ThingSpeak's plain-text `/update` endpoint. Its response is
the entry ID (or `0`), which is compatible with the firmware's `response.toInt()`
logic. The prior `/update.json` endpoint returns JSON and was incorrectly parsed
as a plain integer in v2, potentially reporting false `TS:ERR`.

Serial diagnostics include:
- `#TS_SEND`: channel and submitted field values (no write key)
- `#TS_OK`: accepted update and entry ID
- `#TS_FAIL`: HTTP status, response body and transport error
- `#WIFI_OK` / `#WIFI_WAIT`: Wi-Fi connection state
- `#LIVE`: current sensor snapshot and latest cloud success flags
- CSV rows: continuous local sensor and analysis data

A `#TS_FAIL` with HTTP 200 and response `0` means ThingSpeak rejected the
write or did not create an entry; check channel write key, field configuration,
and ThingSpeak update-rate restrictions. A negative HTTP code indicates a
transport/TLS/connectivity error. Do not share write keys in screenshots/logs.
