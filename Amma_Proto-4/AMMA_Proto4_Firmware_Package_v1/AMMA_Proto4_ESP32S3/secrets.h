#pragma once
// Copy to secrets.h and fill in locally. NEVER upload/share secrets.h.
// The Write API keys shown in earlier screenshots should be regenerated first.

#define AMMA_WIFI_SSID "yash360"
#define AMMA_WIFI_PASSWORD "22333444"

#define AMMA_TS_SENSOR_WRITE_KEY "VTRRZYWWJUXE5SKQ"
#define AMMA_TS_ANALYSIS_WRITE_KEY "1BSLOTDOC30EXTE6"

// HTTPS trust anchor for api.thingspeak.com.
// Paste the verified root CA PEM certificate for the current server chain.
// Obtain it from a trusted certificate source / inspect the server certificate
// chain. Do not use WiFiClientSecure::setInsecure() in deployed firmware.
static const char AMMA_THINGSPEAK_ROOT_CA[] = R"AMMACERT(
-----BEGIN CERTIFICATE-----
PASTE_VERIFIED_ROOT_CA_PEM_HERE
-----END CERTIFICATE-----
)AMMACERT";
