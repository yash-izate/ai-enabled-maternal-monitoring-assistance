
#include "piezo_event_detector.h"

#include <stdlib.h>

#include "config.h"

namespace amma {

PiezoEventDetector::PiezoEventDetector() {
    reset();
}


void PiezoEventDetector::reset() {
    counters.left = 0;
    counters.right = 0;
    counters.combined = 0;

    detectorStatus.signalValid = false;
    detectorStatus.leftSaturated = false;
    detectorStatus.rightSaturated = false;
    detectorStatus.eventDetected = false;

    lastLeftEvent.side = PiezoSide::LEFT;
    lastLeftEvent.timestampUs = 0;
    lastLeftEvent.peakAmplitude = 0;
    lastLeftEvent.valid = false;

    lastRightEvent.side = PiezoSide::RIGHT;
    lastRightEvent.timestampUs = 0;
    lastRightEvent.peakAmplitude = 0;
    lastRightEvent.valid = false;

    lastLeftEventTimeUs = 0;
    lastRightEventTimeUs = 0;
    lastCombinedEventTimeUs = 0;

    leftEventPending = false;
    rightEventPending = false;

    pendingLeftEventTimeUs = 0;
    pendingRightEventTimeUs = 0;

    previousLeftRaw = 0;
    previousRightRaw = 0;

    hasPreviousSample = false;
}


uint32_t PiezoEventDetector::elapsedUs(
    uint32_t current,
    uint32_t previous
) {
    // Unsigned subtraction safely handles micros() rollover.
    return current - previous;
}


void PiezoEventDetector::updateSignalQuality(
    const PiezoSample& sample
) {
    detectorStatus.leftSaturated =
        sample.leftStatus == SensorStatus::SATURATED;

    detectorStatus.rightSaturated =
        sample.rightStatus == SensorStatus::SATURATED;

    const bool leftValid =
        sample.leftStatus == SensorStatus::OK;

    const bool rightValid =
        sample.rightStatus == SensorStatus::OK;

    detectorStatus.signalValid =
        leftValid || rightValid;
}


bool PiezoEventDetector::detectLeftEvent(
    const PiezoSample& sample
) {
    if (sample.leftStatus != SensorStatus::OK) {
        return false;
    }

    if (!hasPreviousSample) {
        return false;
    }

    const int32_t difference =
        (int32_t)sample.leftRaw -
        (int32_t)previousLeftRaw;

    const int32_t amplitude =
        abs(difference);

    if (amplitude < cfg::PIEZO_EVENT_THRESHOLD_COUNTS) {
        return false;
    }

    if (lastLeftEvent.valid &&
        elapsedUs(
            sample.timestampUs,
            lastLeftEventTimeUs
        ) < cfg::PIEZO_REFRACTORY_US) {
        return false;
    }

    return true;
}


bool PiezoEventDetector::detectRightEvent(
    const PiezoSample& sample
) {
    if (sample.rightStatus != SensorStatus::OK) {
        return false;
    }

    if (!hasPreviousSample) {
        return false;
    }

    const int32_t difference =
        (int32_t)sample.rightRaw -
        (int32_t)previousRightRaw;

    const int32_t amplitude =
        abs(difference);

    if (amplitude < cfg::PIEZO_EVENT_THRESHOLD_COUNTS) {
        return false;
    }

    if (lastRightEvent.valid &&
        elapsedUs(
            sample.timestampUs,
            lastRightEventTimeUs
        ) < cfg::PIEZO_REFRACTORY_US) {
        return false;
    }

    return true;
}


void PiezoEventDetector::registerLeftEvent(
    const PiezoSample& sample
) {
    const int32_t difference =
        (int32_t)sample.leftRaw -
        (int32_t)previousLeftRaw;

    lastLeftEvent.side = PiezoSide::LEFT;
    lastLeftEvent.timestampUs = sample.timestampUs;
    lastLeftEvent.peakAmplitude =
        (int16_t)abs(difference);
    lastLeftEvent.valid = true;

    lastLeftEventTimeUs = sample.timestampUs;

    counters.left++;

    leftEventPending = true;
    pendingLeftEventTimeUs = sample.timestampUs;
}


void PiezoEventDetector::registerRightEvent(
    const PiezoSample& sample
) {
    const int32_t difference =
        (int32_t)sample.rightRaw -
        (int32_t)previousRightRaw;

    lastRightEvent.side = PiezoSide::RIGHT;
    lastRightEvent.timestampUs = sample.timestampUs;
    lastRightEvent.peakAmplitude =
        (int16_t)abs(difference);
    lastRightEvent.valid = true;

    lastRightEventTimeUs = sample.timestampUs;

    counters.right++;

    rightEventPending = true;
    pendingRightEventTimeUs = sample.timestampUs;
}


void PiezoEventDetector::updateCombinedEventLogic(
    uint32_t currentTimeUs
) {
    if (leftEventPending && rightEventPending) {
        const uint32_t leftToRight =
            elapsedUs(
                pendingRightEventTimeUs,
                pendingLeftEventTimeUs
            );

        const uint32_t rightToLeft =
            elapsedUs(
                pendingLeftEventTimeUs,
                pendingRightEventTimeUs
            );

        const uint32_t separation =
            (leftToRight < rightToLeft)
                ? leftToRight
                : rightToLeft;

        if (separation <= cfg::PIEZO_MERGE_WINDOW_US) {
            counters.combined++;

            lastCombinedEventTimeUs =
                (leftToRight < rightToLeft)
                    ? pendingRightEventTimeUs
                    : pendingLeftEventTimeUs;

            leftEventPending = false;
            rightEventPending = false;

            return;
        }
    }

    // Expire an unmatched event after the merge window.
    if (leftEventPending &&
        elapsedUs(
            currentTimeUs,
            pendingLeftEventTimeUs
        ) > cfg::PIEZO_MERGE_WINDOW_US) {
        leftEventPending = false;
    }

    if (rightEventPending &&
        elapsedUs(
            currentTimeUs,
            pendingRightEventTimeUs
        ) > cfg::PIEZO_MERGE_WINDOW_US) {
        rightEventPending = false;
    }
}


bool PiezoEventDetector::process(
    const PiezoSample& sample
) {
    detectorStatus.eventDetected = false;

    updateSignalQuality(sample);

    if (!detectorStatus.signalValid) {
        hasPreviousSample = false;
        return false;
    }

    if (!hasPreviousSample) {
        previousLeftRaw = sample.leftRaw;
        previousRightRaw = sample.rightRaw;
        hasPreviousSample = true;
        return false;
    }

    const bool leftDetected =
        detectLeftEvent(sample);

    const bool rightDetected =
        detectRightEvent(sample);

    if (leftDetected) {
        registerLeftEvent(sample);
    }

    if (rightDetected) {
        registerRightEvent(sample);
    }

    detectorStatus.eventDetected =
        leftDetected || rightDetected;

    updateCombinedEventLogic(sample.timestampUs);

    // Update previous readings after event calculations.
    previousLeftRaw = sample.leftRaw;
    previousRightRaw = sample.rightRaw;

    return detectorStatus.eventDetected;
}


EventCounters PiezoEventDetector::getCounters() const {
    return counters;
}


EventDetectorStatus PiezoEventDetector::getStatus() const {
    return detectorStatus;
}


PiezoEvent PiezoEventDetector::getLastLeftEvent() const {
    return lastLeftEvent;
}


PiezoEvent PiezoEventDetector::getLastRightEvent() const {
    return lastRightEvent;
}

} // namespace amma
