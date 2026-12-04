#include "gauge_motion.h"

#include <algorithm>
#include <cmath>

namespace gauge {
namespace {

Point rounded(float x, float y) {
  return {static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y))};
}

float angle(float percent) {
  constexpr float kRadiansPerDegree = 0.01745329252f;
  // TFT_eSPI's arc starts at six o'clock; screen-space polar angles start at three.
  return (kArcStart + 90 + kArcSweep * (percent / 100.0f)) * kRadiansPerDegree;
}

}  // namespace

Point polarPoint(float percent, int radius) {
  const float a = angle(percent);
  return rounded(radius * std::cos(a), radius * std::sin(a));
}

Needle needleAt(float percent) {
  constexpr int kLength = 69;
  constexpr int kTail = 8;
  constexpr int kHalfWidth = 4;
  const float a = angle(percent);
  const float x = std::cos(a);
  const float y = std::sin(a);
  return {rounded(kLength * x, kLength * y),
          rounded(-kTail * x - kHalfWidth * y, -kTail * y + kHalfWidth * x),
          rounded(-kTail * x + kHalfWidth * y, -kTail * y - kHalfWidth * x)};
}

Bounds Needle::bounds() const {
  const int x0 = std::min({tip.x, left.x, right.x, -kHubRadius});
  const int y0 = std::min({tip.y, left.y, right.y, -kHubRadius});
  const int x1 = std::max({tip.x, left.x, right.x, kHubRadius});
  const int y1 = std::max({tip.y, left.y, right.y, kHubRadius});
  return {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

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
