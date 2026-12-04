#include "gauge_motion.h"

#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

namespace {

void checksSweepAndPatchBounds() {
  const auto zero = gauge::needleAt(0).tip;
  const auto mid = gauge::needleAt(50).tip;
  const auto full = gauge::needleAt(100).tip;
  assert(zero.x < 0 && zero.y > 0);
  assert(mid.x == 0 && mid.y < 0);
  assert(full.x > 0 && full.y > 0);

  for (int step = 0; step <= 10000; ++step) {
    const auto area = gauge::needleAt(step / 100.0f).bounds();
    const int right = area.left + area.width - 1;
    const int bottom = area.top + area.height - 1;
    assert(area.left >= gauge::kTileLeft && right < gauge::kTileLeft + gauge::kTileWidth);
    assert(area.top >= gauge::kTileTop && bottom < gauge::kTileTop + gauge::kTileHeight);
    for (int x : {area.left, right}) {
      for (int y : {area.top, bottom}) {
        assert(x * x + y * y < gauge::kCoreRadius * gauge::kCoreRadius);
      }
    }
  }
}

void reachesTargetsAndRetargetsWithoutJumping() {
  gauge::NeedleMotion motion;
  motion.setTarget(100, 10);
  assert(motion.advance(10) == 0);
  assert(motion.advance(10 + gauge::kTransitionMs / 2) == 50);
  motion.setTarget(100, 200);
  assert(motion.advance(10 + gauge::kTransitionMs) == 100);
  assert(!motion.moving());

  motion.setTarget(0, 1000);
  const uint32_t midpoint = 1000 + gauge::kTransitionMs / 2;
  const float before = motion.advance(midpoint);
  motion.setTarget(75, midpoint);
  assert(motion.advance(midpoint) == before);
  assert(motion.advance(midpoint + gauge::kTransitionMs / 2) > before);
  assert(motion.advance(midpoint + gauge::kTransitionMs) == 75);
  assert(motion.advance(0) == 75);
}

void handlesCounterWrapAndDropsMissedFrames() {
  constexpr auto max = std::numeric_limits<uint32_t>::max();
  gauge::NeedleMotion motion;
  motion.setTarget(100, max - 99);
  assert(motion.advance(150) == 50);
  assert(motion.advance(400) == 100);

  gauge::FramePacer frames;
  assert(!frames.ready(gauge::kFrameIntervalUs - 1));
  assert(frames.ready(gauge::kFrameIntervalUs));
  assert(frames.ready(gauge::kFrameIntervalUs * 5));
  assert(!frames.ready(gauge::kFrameIntervalUs * 5 + 1));
  assert(frames.ready(max - 99));
  assert(!frames.ready(gauge::kFrameIntervalUs - 101));
  assert(frames.ready(gauge::kFrameIntervalUs - 100));
}

void completesTheStartupSweepAcrossMillisWrap() {
  constexpr auto max = std::numeric_limits<uint32_t>::max();
  gauge::StartupSweep sweep;
  assert(!sweep.active());
  sweep.start(max - 200);
  assert(sweep.active());
  assert(sweep.advance(max - 200) == 0);
  assert(sweep.advance(174) == 50);
  assert(sweep.advance(549) == 100);
  assert(sweep.active());
  assert(sweep.advance(924) == 50);
  assert(sweep.advance(1299) == 0);
  assert(!sweep.active());
  assert(sweep.advance(2300) == 0);
}

}  // namespace

int main() {
  checksSweepAndPatchBounds();
  reachesTargetsAndRetargetsWithoutJumping();
  handlesCounterWrapAndDropsMissedFrames();
  completesTheStartupSweepAcrossMillisWrap();
  std::puts("Gauge motion: 4 test groups passed");
}
