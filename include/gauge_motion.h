#pragma once

#include <cstdint>

namespace gauge {

constexpr int kArcStart = 50;
constexpr int kArcSweep = 260;
constexpr int kRedZone = 80;
constexpr int kHubRadius = 8;
constexpr int kCoreRadius = 78;
constexpr int kTileLeft = -76;
constexpr int kTileTop = -76;
constexpr int kTileWidth = 153;
constexpr int kTileHeight = 131;
constexpr int kTargetFps = 30;
constexpr uint32_t kFrameIntervalUs = 1000000 / kTargetFps;
constexpr uint32_t kTransitionMs = 500;
constexpr uint32_t kStartupLegMs = 750;

struct Point {
  int x;
  int y;
  bool operator==(const Point& other) const { return x == other.x && y == other.y; }
};

struct Bounds {
  int left;
  int top;
  int width;
  int height;
};

struct Needle {
  Point tip;
  Point left;
  Point right;
  Bounds bounds() const;
  bool operator==(const Needle& other) const {
    return tip == other.tip && left == other.left && right == other.right;
  }
};

Point polarPoint(float percent, int radius);
Needle needleAt(float percent);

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
