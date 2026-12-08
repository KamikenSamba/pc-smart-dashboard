#include "gauge_motion.h"

namespace gauge {

void NeedleMotion::setTarget(float percent, uint32_t now) {
  if (percent == target_) {
    return;
  }
  from_ = advance(now);
  target_ = percent;
  startedAt_ = now;
}

float NeedleMotion::advance(uint32_t now) {
  if (!moving()) {
    return target_;
  }
  const uint32_t elapsed = now - startedAt_;
  if (elapsed >= durationMs_) {
    from_ = target_;
    return target_;
  }
  const float t = static_cast<float>(elapsed) / durationMs_;
  const float eased = t * t * (3.0f - 2.0f * t);
  return from_ + (target_ - from_) * eased;
}

void StartupSweep::start(uint32_t now) {
  phase_ = Phase::Rising;
  motion_.setTarget(100, now);
}

float StartupSweep::advance(uint32_t now) {
  const float position = motion_.advance(now);
  if (!motion_.moving()) {
    if (phase_ == Phase::Rising) {
      // Start the return on this frame so the display reaches the full-scale endpoint.
      motion_.setTarget(0, now);
      phase_ = Phase::Falling;
    } else {
      phase_ = Phase::Idle;
    }
  }
  return position;
}

bool FramePacer::ready(uint32_t nowUs) {
  if (nowUs - previous_ < kFrameIntervalUs) {
    return false;
  }
  previous_ = nowUs;
  return true;
}

}  // namespace gauge
