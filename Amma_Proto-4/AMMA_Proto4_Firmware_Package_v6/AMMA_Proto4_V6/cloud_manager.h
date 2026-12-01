
#ifndef AMMA_V6_CLOUD_MANAGER_H
#define AMMA_V6_CLOUD_MANAGER_H

#include <Arduino.h>
#include "amma_types.h"

namespace amma {

class CloudManager {
public:
    CloudManager();

    // Initialize Wi-Fi and cloud configuration.
    bool begin();

    // Queue the latest sensor and activity data.
    // Does not perform an HTTP request.
    void queueData(const AMMAData& data);

    // Call frequently from loop().
    // Performs cloud operations only when scheduled.
    void update();

    CloudManagerStatus getStatus() const;

    bool isWiFiConnected() const;

private:
    CloudManagerStatus cloudStatus;

    AMMAData queuedData;

    bool dataPending;
    bool initialized;

    uint32_t lastChannel1UploadMs;
    uint32_t lastChannel2UploadMs;

    uint32_t lastWiFiCheckMs;

    bool channel1UploadInProgress;
    bool channel2UploadInProgress;

    void updateWiFiStatus();

    bool uploadChannel1();

    bool uploadChannel2();

    void updateChannelStatus(
        CloudChannelStatus& status,
        bool success,
        int httpCode,
        int responseEntryId
    );

    bool isChannelUploadDue(
        uint32_t currentTimeMs,
        uint32_t lastUploadTimeMs
    ) const;
};

} // namespace amma

#endif
