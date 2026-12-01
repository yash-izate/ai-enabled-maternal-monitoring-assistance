#pragma once
// Copy to secrets.h and fill in locally. NEVER upload/share secrets.h.
// The Write API keys shown in earlier screenshots should be regenerated first.

#define AMMA_WIFI_SSID "Moto101"
#define AMMA_WIFI_PASSWORD "223334444"

#define AMMA_TS_SENSOR_WRITE_KEY "ZDEJVDDDIPH8IVH4"
#define AMMA_TS_ANALYSIS_WRITE_KEY "9N652OLQA3BP1KE1"

// HTTPS trust anchor for api.thingspeak.com.
// Paste the verified root CA PEM certificate for the current server chain.
// Obtain it from a trusted certificate source / inspect the server certificate
// chain. Do not use WiFiClientSecure::setInsecure() in deployed firmware.
static const char AMMA_THINGSPEAK_ROOT_CA[] = R"AMMACERT(
-----BEGIN CERTIFICATE-----
PASTE_VERIFIED_ROOT_CA_PEM_HERE
-----END CERTIFICATE-----
)AMMACERT";
