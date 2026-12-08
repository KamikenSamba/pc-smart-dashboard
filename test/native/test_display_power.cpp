#include "dashboard_model.h"
#include "display_power.h"
#include "shortcut_deck.h"

#include <Arduino.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <esp_system.h>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>

void setup();
void loop();

namespace {

using display_power::Transition;

void tick(uint32_t ms, const char* frame = "") {
  simulatedMicros = ms * 1000;
  drawCalls.clear();
  Serial.queue(frame);
  loop();
}

bool textShown(const char* text) {
  return std::any_of(drawCalls.begin(), drawCalls.end(), [&](const DrawCall& call) {
    return call.kind == DrawKind::Text && call.text == text;
  });
}

void testTimeouts() {
  for (size_t i = 0; i < display_power::kTimeoutSeconds.size(); ++i) {
    display_power::Controller controller;
    const display_power::Settings settings{true, true, static_cast<uint8_t>(i)};
    const uint32_t start = UINT32_MAX - 500;
    controller.begin(start);
    assert(controller.tick(start + uint32_t(settings.seconds()) * 1000 - 1, settings) == Transition::None);
    assert(controller.tick(start + uint32_t(settings.seconds()) * 1000, settings) == Transition::Off);
    assert(!controller.lit());
    controller.received(61000);
    assert(controller.tick(61000, settings) == Transition::On);
    assert(controller.lit());
  }
  display_power::Controller controller;
  controller.begin(0);
  assert(controller.tick(61000, {false, true, 0}) == Transition::None);
  assert(controller.lit());
}

void seedSettings(bool autoWake) {
  dashboard::Settings settings;
  settings.power.autoWake = autoWake;
  settings.touch = {538, 3415, 910, 3160, false};
  const auto record = dashboard::encodeSettings(settings);
  std::memcpy(simulatedNvs.data(), &record, sizeof(record));
  simulatedNvsLength = sizeof(record);
}

void holdRawTouch() {
  simulatedTouchX = 720;
  simulatedTouchY = 2800;
  simulatedTouchZ = 1200;
}

void automaticWake() {
  setup();
  assert(simulatedBacklight == HIGH && textShown("PC SMART DASHBOARD"));
  tick(100, "{\"cpu\":10,\"ram\":25}\n");
  tick(10099, "{\"cpu\":105,\"ram\":25}\n");
  assert(simulatedBacklight == HIGH);
  tick(10100, "{\"type\":\"shortcut_offer\",\"session\":\"0011223344556677\",\"pages\":1}\n");
  assert(simulatedBacklight == LOW);
  Serial.output.clear();
  holdRawTouch();
  tick(10200);
  tick(10300, "{\"cpu\":20,\"ram\":25}\n");
  assert(simulatedBacklight == HIGH && textShown("HOME") && !textShown("PC SMART DASHBOARD"));
  tick(11700);
  assert(!textShown("TOUCH CALIBRATION"));
  simulatedTouchZ = 0;
  tick(11800);
  tick(11900);
  assert(Serial.output.find("shortcut_press") == std::string::npos);
}

void manualWake() {
  seedSettings(false);
  simulatedResetReason = ESP_RST_SW;
  setup();
  assert(simulatedBacklight == HIGH && textShown("HOME") && !textShown("PC SMART DASHBOARD"));
  tick(10000);
  assert(simulatedBacklight == LOW);
  tick(10200, "{\"cpu\":10,\"ram\":25}\n");
  assert(simulatedBacklight == LOW);
  tick(10300);
  holdRawTouch();
  tick(10400);
  tick(10500);
  tick(11400);
  assert(simulatedBacklight == HIGH && textShown("HOME"));
  simulatedTouchZ = 0;
  tick(11425);
  tick(11500);
  assert(Serial.output.find("shortcut_press") == std::string::npos);
}

}  // namespace

int main(int argc, char**) {
  testTimeouts();
  if (argc > 1) manualWake();
  else automaticWake();
  std::puts("Display power: timing, valid-frame wake, touch and reset behavior passed");
}
