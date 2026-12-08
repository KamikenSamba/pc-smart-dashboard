#pragma once

#include <cstdint>

namespace gauge {

constexpr int kRedZone = 80;
constexpr int kTargetFps = 30;
constexpr uint32_t kFrameIntervalUs = 1000000 / kTargetFps;
constexpr uint32_t kTransitionMs = 500;
constexpr uint32_t kStartupLegMs = 750;

class NeedleMotion {
 public:
  explicit NeedleMotion(uint32_t durationMs = kTransitionMs) : durationMs_(durationMs) {}
  void setTarget(float percent, uint32_t now);
  float advance(uint32_t now);
  bool moving() const { return from_ != target_; }

 private:
  uint32_t durationMs_;
  float from_ = 0;
  float target_ = 0;
  uint32_t startedAt_ = 0;
};

class StartupSweep {
 public:
  void start(uint32_t now);
  float advance(uint32_t now);
  bool active() const { return phase_ != Phase::Idle; }

 private:
  enum class Phase { Idle, Rising, Falling };

  NeedleMotion motion_{kStartupLegMs};
  Phase phase_ = Phase::Idle;
};

class FramePacer {
 public:
  bool ready(uint32_t nowUs);

 private:
  uint32_t previous_ = 0;
};

}  // namespace gauge
