#include "gauge_motion.h"

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <string_view>

void setup();
void loop();

namespace {

auto findText(std::string_view text) {
  return std::find_if(drawCalls.begin(), drawCalls.end(), [text](const DrawCall& call) {
    return call.kind == DrawKind::Text && call.text == text;
  });
}

bool containsText(std::string_view text) {
  return findText(text) != drawCalls.end();
}

int needlesAt(float percent) {
  const auto point = gauge::needleAt(percent).tip;
  return std::count_if(drawCalls.begin(), drawCalls.end(), [point](const DrawCall& call) {
    return call.kind == DrawKind::Triangle && call.x == point.x - gauge::kTileLeft &&
           call.y == point.y - gauge::kTileTop;
  });
}

void step(uint32_t now, std::string_view frame = {}) {
  drawCalls.clear();
  simulatedMicros = now * 1000;
  Serial.queue(frame);
  loop();
}

void exerciseLiveSerial(uint16_t titleColor) {
  step(200, "{\"cpu\":12,\"ram\":34}\n");
  assert(containsText("CONNECTED") && containsText("12%") && containsText("34%"));

  step(375, "{\"cpu\":101,\"ram\":7}\n");
  assert(containsText("DATA ERROR") && !containsText("7%"));
  assert(needlesAt(50) == 2 && !containsText("50%"));

  step(750, "{\"cpu\":62,\"ram\":23}\n");
  assert(needlesAt(100) == 2 && !containsText("100%"));
  assert(containsText("62%") && containsText("23%"));

  step(1125);
  assert(needlesAt(50) == 2);

  // A frame received on the handoff tick must become the first live target.
  step(1500, "{\"cpu\":26,\"ram\":58}\n");
  assert(needlesAt(0) == 2 && !containsText("0%"));
  assert(containsText("26%") && containsText("58%"));
  const auto title = findText("PC SMART DASHBOARD");
  assert(title != drawCalls.end() && title->color != titleColor);

  step(1750, "{\"cpu\":80,\"ram\":\"50\"}\n");
  assert(containsText("DATA ERROR") && !containsText("80%"));
  assert(needlesAt(13) == 1 && needlesAt(29) == 1);

  step(2000);
  assert(needlesAt(26) == 1 && needlesAt(58) == 1);
  step(6499);
  assert(!containsText("NO SIGNAL"));
  step(6500);
  assert(containsText("NO SIGNAL"));
  step(6534, "{\"cpu\":10,\"ram\":20}\n");
  assert(containsText("CONNECTED") && containsText("10%") && containsText("20%"));
}

void exerciseStartupWithoutSerial() {
  step(750);
  assert(needlesAt(100) == 2 && !containsText("100%"));
  step(1500);
  assert(needlesAt(0) == 2);
  step(2000);
  assert(drawCalls.empty());
  step(4999);
  assert(!containsText("NO SIGNAL"));
  step(5000);
  assert(containsText("NO SIGNAL"));
}

}  // namespace

int main(int argc, char** argv) {
  setup();
  const auto title = findText("PC SMART DASHBOARD");
  assert(title != drawCalls.end() && containsText("WAITING FOR DATA"));
  const auto titleColor = title->color;
  step(0);
  if (argc > 1 && std::string_view(argv[1]) == "idle") {
    exerciseStartupWithoutSerial();
    std::puts("Gauge startup: idle and timeout passed");
  } else {
    exerciseLiveSerial(titleColor);
    std::puts("Gauge startup: live receive, endpoints, handoff and recovery passed");
  }
}
