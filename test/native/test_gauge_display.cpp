#include "gauge_display.h"
#include "dashboard_model.h"
#include "shortcut_deck.h"
#include <Preferences.h>

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>

namespace {

bool containsText(const char* text) {
  return std::any_of(drawCalls.begin(), drawCalls.end(), [text](const DrawCall& call) {
    return call.kind == DrawKind::Text && call.text.find(text) != std::string::npos;
  });
}

int count(DrawKind kind) {
  return std::count_if(drawCalls.begin(), drawCalls.end(), [kind](const DrawCall& call) {
    return call.kind == kind;
  });
}

void tick(uint32_t now) {
  simulatedMicros = now * 1000;
  gauge_display::tick(now);
}

}  // namespace

int main(int argc, char** argv) {
  spriteAllocationWorks = argc < 2 || std::strcmp(argv[1], "direct") != 0;
  dashboard::Settings settings;
  settings.touch = {538, 3415, 910, 3160, false};
  const auto record = dashboard::encodeSettings(settings);
  std::memcpy(simulatedNvs.data(), &record, sizeof(record));
  simulatedNvsLength = sizeof(record);
  gauge_display::begin();
  assert(containsText("HOME"));
  for (size_t slot = 0; slot < dashboard::kHomeSlots; ++slot) {
    const auto card = dashboard::homeShortcutArea(slot);
    assert(std::any_of(drawCalls.begin(), drawCalls.end(), [&](const DrawCall& call) {
      return call.kind == DrawKind::Outline && call.x == card.x && call.y == card.y &&
             call.width == card.width && call.height == card.height;
    }));
    assert(card.x >= 0 && card.x + card.width <= 480 && card.y + card.height < dashboard::kNavTop);
  }
  assert(containsText("CPU") && containsText("RAM"));
  assert(containsText("WAITING FOR DATA"));
  assert(count(DrawKind::Screen) == 1);
  assert(count(DrawKind::Arc) == 4);
  assert(std::count_if(drawCalls.begin(), drawCalls.end(), [](const DrawCall& call) {
    return call.kind == DrawKind::Arc && call.width == 258 && call.height == 310;
  }) == 2);
  assert(count(DrawKind::SpritePatch) == (spriteAllocationWorks ? 2 : 0));

  drawCalls.clear();
  tick(100);
  gauge_display::updateUsage({100, 35}, 100);
  tick(120);
  assert(drawCalls.empty());
  tick(170);
  assert(containsText("100%") && containsText("35%"));
  assert(count(DrawKind::SpritePatch) == (spriteAllocationWorks ? 6 : 0));
  assert(std::all_of(drawCalls.begin(), drawCalls.end(), [](const DrawCall& call) {
    return call.kind != DrawKind::SpritePatch || call.y + call.height <= dashboard::homeShortcutArea(0).y;
  }));
  assert(count(DrawKind::Triangle) == (spriteAllocationWorks ? 2 : 4));
  assert(count(DrawKind::Screen) == 0 && count(DrawKind::Outline) == 0 && count(DrawKind::Arc) == 0);

  drawCalls.clear();
  gauge_display::updateLinkStatus(LinkStatus::NoSignal);
  gauge_display::updateLinkStatus(LinkStatus::NoSignal);
  assert(drawCalls.size() == 2 && containsText("NO SIGNAL"));
  tick(700);
  drawCalls.clear();
  tick(800);
  assert(drawCalls.empty());
  gauge_display::updateLinkStatus(LinkStatus::Connected);
  gauge_display::updateUsage({5, 7}, 800);
  tick(900);
  assert(containsText("CONNECTED") && containsText("5%") && containsText("7%"));

  drawCalls.clear();
  tick(1200);
  assert(!containsText("HEAP"));
  simulatedTouchX = 1560;
  simulatedTouchY = 3330;
  simulatedTouchZ = 1200;
  for (uint32_t now = 1225; now <= 1325; now += 25) tick(now);
  simulatedTouchZ = 0;
  for (uint32_t now = 1350; now <= 1450; now += 25) tick(now);
  assert(containsText("STATUS"));
  assert(containsText("HEAP 170000"));
  assert(containsText("MAX BLOCK 95000"));
  assert(containsText("PSRAM 0 B"));
  assert(containsText(spriteAllocationWorks ? "SPRITE" : "DIRECT"));
  assert(containsText("LAST / MAX"));
  assert(std::all_of(drawCalls.begin(), drawCalls.end(), [](const DrawCall& call) {
    if (call.kind != DrawKind::Text || (call.text.find("HEAP") != 0 && call.text.find("DRAW") != 0)) return true;
    return call.y - 4 >= dashboard::kResetPeaks.y + dashboard::kResetPeaks.height &&
           call.y + 4 < dashboard::kNavTop;
  }));
  std::puts(spriteAllocationWorks ? "Gauge display: sprite path passed" : "Gauge display: direct fallback passed");
}
