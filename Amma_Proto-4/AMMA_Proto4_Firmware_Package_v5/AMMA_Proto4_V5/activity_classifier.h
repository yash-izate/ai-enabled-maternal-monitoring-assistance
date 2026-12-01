// AMMA V5 Improved Activity Classifier
// ESP32-S3 + MPU6050
//
// Heuristic classifier for prototype testing.
// Not a trained ML model and not clinically validated.
//
// Assumes nominal 100 Hz input:
//   Window = 100 samples = approximately 1 second
//   Hop    = 50 samples  = approximately 0.5 second
//
// Sensor placement and orientation affect posture classification.
// Calibrate thresholds using recordings from the actual mounting position.

#pragma once

#include <cmath>
#include <cstdint>

namespace act {

enum class Activity : uint8_t {
  Unknown,
  Sitting,
  Standing,
  Walking,
  Lying,
  SitStand,
  Moving,
  kCount
};

inline const char* label(Activity a) {
  switch (a) {
    case Activity::Sitting:  return "SITTING";
    case Activity::Standing: return "STANDING";
    case Activity::Walking:  return "WALKING";
    case Activity::Lying:    return "LYING";
    case Activity::SitStand: return "SIT/STAND";
    case Activity::Moving:   return "MOVING";
    default:                 return "WAIT";
  }
}

struct Sample {
  float ax, ay, az;
  float gx, gy, gz;
};

struct Config {
  // Acceleration units: m/s^2
  float lyingAz = 7.0f;
  float walkSd = 0.50f;
  float movingSd = 0.12f;
  float walkAxRange = 2.3f;
  float sitPitchDeg = 13.0f;
  float postureDeltaAz = 0.60f;

  // Gyroscope units: rad/s
  float movingGyroRms = 0.08f;
  float walkingGyroRms = 0.25f;

  // Posture-change confirmation
  uint8_t postureConfirmWindows = 2;
};

class Classifier {
 public:
  static constexpr int kWindow = 100;
  static constexpr int kHop = 50;
  static constexpr int kVotes = 5;

  explicit Classifier(const Config& cfg = Config{})
      : cfg_(cfg) {}

  bool push(const Sample& s) {
    buffer_[head_] = s;

    head_ = (head_ + 1) % kWindow;

    if (filled_ < kWindow) {
      ++filled_;
    }

    ++samplesSinceHop_;

    if (filled_ < kWindow || samplesSinceHop_ < kHop) {
      return false;
    }

    samplesSinceHop_ = 0;
    classifyWindow();
    return true;
  }

  Activity activity() const {
    return current_;
  }

 private:
  struct Features {
    float meanAx;
    float meanAy;
    float meanAz;

    float accelerationMagnitudeMean;
    float accelerationMagnitudeSd;

    float axRange;

    float gyroRms;
    float gyroXAbs;
    float gyroYAbs;
    float gyroZAbs;
  };

  Features calculateFeatures() const {
    float sumAx = 0.0f;
    float sumAy = 0.0f;
    float sumAz = 0.0f;

    float sumMagnitude = 0.0f;
    float sumGyroSq = 0.0f;

    float sumGxAbs = 0.0f;
    float sumGyAbs = 0.0f;
    float sumGzAbs = 0.0f;

    float axMin = buffer_[0].ax;
    float axMax = buffer_[0].ax;

    float magnitude[kWindow];

    for (int i = 0; i < kWindow; ++i) {
      const Sample& s = buffer_[i];

      const float mag = sqrtf(
          s.ax * s.ax +
          s.ay * s.ay +
          s.az * s.az
      );

      magnitude[i] = mag;

      sumAx += s.ax;
      sumAy += s.ay;
      sumAz += s.az;

      sumMagnitude += mag;

      sumGyroSq +=
          s.gx * s.gx +
          s.gy * s.gy +
          s.gz * s.gz;

      sumGxAbs += fabsf(s.gx);
      sumGyAbs += fabsf(s.gy);
      sumGzAbs += fabsf(s.gz);

      if (s.ax < axMin) axMin = s.ax;
      if (s.ax > axMax) axMax = s.ax;
    }

    const float meanMagnitude =
        sumMagnitude / kWindow;

    float variance = 0.0f;

    for (int i = 0; i < kWindow; ++i) {
      const float d = magnitude[i] - meanMagnitude;
      variance += d * d;
    }

    variance /= kWindow;

    Features f;

    f.meanAx = sumAx / kWindow;
    f.meanAy = sumAy / kWindow;
    f.meanAz = sumAz / kWindow;

    f.accelerationMagnitudeMean = meanMagnitude;
    f.accelerationMagnitudeSd = sqrtf(variance);

    f.axRange = axMax - axMin;

    f.gyroRms = sqrtf(sumGyroSq / (3.0f * kWindow));

    f.gyroXAbs = sumGxAbs / kWindow;
    f.gyroYAbs = sumGyAbs / kWindow;
    f.gyroZAbs = sumGzAbs / kWindow;

    return f;
  }

  Activity classifyRaw(const Features& f) {
    const float movementScore =
        f.accelerationMagnitudeSd;

    const bool gyroMoving =
        f.gyroRms >= cfg_.movingGyroRms;

    const bool strongMovement =
        movementScore >= cfg_.walkSd ||
        f.gyroRms >= cfg_.walkingGyroRms;

    // Lying rule is mounting-dependent.
    // This preserves the V5 assumption that positive Z
    // acceleration above the configured threshold indicates lying.
    if (f.meanAz > cfg_.lyingAz) {
      postureReferenceValid_ = false;
      wasMoving_ = false;
      return Activity::Lying;
    }

    // Strong dynamic activity.
    if (strongMovement) {
      wasMoving_ = true;

      if (f.axRange >= cfg_.walkAxRange ||
          f.gyroYAbs > f.gyroXAbs) {
        return Activity::Walking;
      }

      return Activity::SitStand;
    }

    // Moderate movement or gyro activity.
    if (movementScore >= cfg_.movingSd || gyroMoving) {
      wasMoving_ = true;
      return Activity::Moving;
    }

    // Static posture estimation.
    const float pitchDeg =
        atan2f(f.meanAz, f.meanAy) *
        57.2957795f;

    Activity estimatedPosture =
        pitchDeg >= cfg_.sitPitchDeg
            ? Activity::Sitting
            : Activity::Standing;

    // If movement preceded a posture change, use the
    // change in mean Z acceleration as an additional cue.
    if (postureReferenceValid_ && wasMoving_) {
      const float deltaAz =
          fabsf(f.meanAz - referenceAz_);

      if (deltaAz >= cfg_.postureDeltaAz) {
        estimatedPosture =
            f.meanAz > referenceAz_
                ? Activity::Sitting
                : Activity::Standing;
      }
    }

    referenceAz_ = f.meanAz;
    postureReferenceValid_ = true;
    wasMoving_ = false;

    // Hysteresis: do not immediately change the stable
    // posture based on one noisy window.
    if (estimatedPosture != stablePosture_) {
      if (estimatedPosture == candidatePosture_) {
        if (candidateCount_ < 255) {
          ++candidateCount_;
        }
      } else {
        candidatePosture_ = estimatedPosture;
        candidateCount_ = 1;
      }

      if (candidateCount_ >= cfg_.postureConfirmWindows) {
        stablePosture_ = estimatedPosture;
        candidateCount_ = 0;
      }
    } else {
      candidateCount_ = 0;
      candidatePosture_ = stablePosture_;
    }

    return stablePosture_;
  }

  void classifyWindow() {
    const Features f = calculateFeatures();

    const Activity raw = classifyRaw(f);

    votes_[voteHead_] = raw;
    voteHead_ = (voteHead_ + 1) % kVotes;

    if (voteCount_ < kVotes) {
      ++voteCount_;
    }

    uint8_t tally[static_cast<int>(Activity::kCount)] = {};

    for (int i = 0; i < voteCount_; ++i) {
      ++tally[static_cast<int>(votes_[i])];
    }

    Activity best = raw;
    uint8_t bestVotes = 0;

    for (int i = 0; i < static_cast<int>(Activity::kCount); ++i) {
      if (tally[i] > bestVotes) {
        bestVotes = tally[i];
        best = static_cast<Activity>(i);
      }
    }

    current_ = best;
  }

  Config cfg_;

  Sample buffer_[kWindow] = {};

  int head_ = 0;
  int filled_ = 0;
  int samplesSinceHop_ = 0;

  Activity votes_[kVotes] = {};
  int voteHead_ = 0;
  int voteCount_ = 0;

  Activity current_ = Activity::Unknown;

  Activity stablePosture_ = Activity::Standing;
  Activity candidatePosture_ = Activity::Standing;

  uint8_t candidateCount_ = 0;

  float referenceAz_ = 0.0f;

  bool postureReferenceValid_ = false;
  bool wasMoving_ = false;
};

}  // namespace act