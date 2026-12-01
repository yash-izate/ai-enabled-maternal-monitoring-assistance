// AMMA V5 activity classifier header.
// Trial-tuned heuristics from the supplied 100 Hz recordings; not clinically validated.
#pragma once
#include <cmath>
#include <cstdint>

namespace act {
enum class Activity : uint8_t { Unknown, Sitting, Standing, Walking, Lying, SitStand, Moving, kCount };

inline const char* label(Activity a) {
  switch (a) {
    case Activity::Sitting: return "SITTING";
    case Activity::Standing: return "STANDING";
    case Activity::Walking: return "WALKING";
    case Activity::Lying: return "LYING";
    case Activity::SitStand: return "SIT/STAND";
    case Activity::Moving: return "MOVING";
    default: return "WAIT";
  }
}
struct Sample { float ax, ay, az, gx, gy, gz; };

struct Config {
  float lyingAz = 7.0f;
  float walkSd = 0.5f;
  float movingSd = 0.12f;
  float walkAxRange = 2.3f;
  float sitPitchDeg = 13.0f;
  float postureDeltaAz = 0.6f;
};

class Classifier {
 public:
  static constexpr int kWindow = 100;
  static constexpr int kHop = 50;
  static constexpr int kVotes = 5;
  explicit Classifier(const Config& cfg = Config{}) : cfg_(cfg) {}

  bool push(const Sample& s) {
    buf_[head_] = s;
    head_ = (head_ + 1) % kWindow;
    if (filled_ < kWindow) ++filled_;
    if (++sinceHop_ < kHop || filled_ < kWindow) return false;
    sinceHop_ = 0;
    decide();
    return true;
  }
  Activity activity() const { return current_; }

 private:
  struct Feat { float ay, az, sd, axRange, gxAbs, gyAbs; };
  Feat features() const {
    float sumAy=0, sumAz=0, sumMag=0, sumGx=0, sumGy=0;
    float axMin=buf_[0].ax, axMax=buf_[0].ax;
    float mags[kWindow];
    for (int i=0;i<kWindow;i++) {
      const Sample& s=buf_[i];
      mags[i]=sqrtf(s.ax*s.ax+s.ay*s.ay+s.az*s.az);
      sumMag+=mags[i]; sumAy+=s.ay; sumAz+=s.az;
      sumGx+=fabsf(s.gx); sumGy+=fabsf(s.gy);
      if(s.ax<axMin) axMin=s.ax;
      if(s.ax>axMax) axMax=s.ax;
    }
    const float meanMag=sumMag/kWindow;
    float var=0;
    for(int i=0;i<kWindow;i++) var+=(mags[i]-meanMag)*(mags[i]-meanMag);
    return {sumAy/kWindow,sumAz/kWindow,sqrtf(var/kWindow),axMax-axMin,sumGx/kWindow,sumGy/kWindow};
  }
  Activity rawClass(const Feat& f) {
    if (f.az > cfg_.lyingAz) { hasRef_=false; moved_=false; return Activity::Lying; }
    if (f.sd >= cfg_.walkSd) {
      moved_=true;
      if (f.axRange >= cfg_.walkAxRange || f.gyAbs > f.gxAbs) {
        posture_=Activity::Standing; hasRef_=false; return Activity::Walking;
      }
      return Activity::SitStand;
    }
    if (f.sd >= cfg_.movingSd) { moved_=true; return Activity::Moving; }
    if (!hasRef_) {
      const float pitch=atan2f(f.az,f.ay)*57.2957795f;
      posture_=pitch>=cfg_.sitPitchDeg ? Activity::Sitting : Activity::Standing;
    } else if (moved_ && fabsf(f.az-refAz_)>=cfg_.postureDeltaAz) {
      posture_=f.az>refAz_ ? Activity::Sitting : Activity::Standing;
    }
    refAz_=f.az; hasRef_=true; moved_=false;
    return posture_;
  }
  void decide() {
    votes_[voteHead_]=rawClass(features());
    voteHead_=(voteHead_+1)%kVotes;
    if(voteCount_<kVotes) ++voteCount_;
    uint8_t tally[static_cast<int>(Activity::kCount)]={0};
    for(int i=0;i<voteCount_;i++) ++tally[static_cast<int>(votes_[i])];
    Activity best=votes_[(voteHead_+kVotes-1)%kVotes];
    for(int i=0;i<voteCount_;i++)
      if(tally[static_cast<int>(votes_[i])]>tally[static_cast<int>(best)]) best=votes_[i];
    current_=best;
  }
  Config cfg_;
  Sample buf_[kWindow]={};
  int head_=0, filled_=0, sinceHop_=0;
  Activity votes_[kVotes]={};
  int voteHead_=0, voteCount_=0;
  Activity current_=Activity::Unknown, posture_=Activity::Standing;
  float refAz_=0;
  bool hasRef_=false, moved_=false;
};
} // namespace act
