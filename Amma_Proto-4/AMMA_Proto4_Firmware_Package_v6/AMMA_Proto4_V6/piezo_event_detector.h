
#ifndef AMMA_V6_PIEZO_EVENT_DETECTOR_H
#define AMMA_V6_PIEZO_EVENT_DETECTOR_H

#include <Arduino.h>
#include "amma_types.h"

namespace amma {

class PiezoEventDetector {
public:
    PiezoEventDetector();

    void reset();

    // Process one pair of piezo readings.
    // Returns true if a new event was detected on either side.
    bool process(const PiezoSample& sample);

    EventCounters getCounters() const;

    EventDetectorStatus getStatus() const;

    // Retrieve the most recent event detected on each side.
    PiezoEvent getLastLeftEvent() const;
    PiezoEvent getLastRightEvent() const;

private:
    EventCounters counters;
    EventDetectorStatus detectorStatus;

    PiezoEvent lastLeftEvent;
    PiezoEvent lastRightEvent;

    uint32_t lastLeftEventTimeUs;
    uint32_t lastRightEventTimeUs;

    uint32_t lastCombinedEventTimeUs;

    bool leftEventPending;
    bool rightEventPending;

    uint32_t pendingLeftEventTimeUs;
    uint32_t pendingRightEventTimeUs;

    int16_t previousLeftRaw;
    int16_t previousRightRaw;

    bool hasPreviousSample;

    // Convert unsigned elapsed time safely across micros() rollover.
    static uint32_t elapsedUs(
        uint32_t current,
        uint32_t previous
    );

    bool detectLeftEvent(
        const PiezoSample& sample
    );

    bool detectRightEvent(
        const PiezoSample& sample
    );

    void registerLeftEvent(
        const PiezoSample& sample
    );

    void registerRightEvent(
        const PiezoSample& sample
    );

    void updateCombinedEventLogic(
        uint32_t currentTimeUs
    );

    void updateSignalQuality(
        const PiezoSample& sample
    );
};

} // namespace amma

#endif
