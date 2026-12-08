#include "dashboard_model.h"

#include <Arduino.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <string_view>

void setup();
void loop();

namespace {

uint32_t now = 0;

bool hasText(std::string_view text) {
  return std::any_of(drawCalls.begin(), drawCalls.end(), [text](const DrawCall& call) {
    return call.kind == DrawKind::Text && call.text == text;
  });
}

void advance(uint32_t ms) {
  for (uint32_t i = 0; i < ms; i += 25) {
    now += 25;
    simulatedMicros = now * 1000;
    loop();
  }
}

dashboard::Position raw(dashboard::Position point) {
  return {300 + point.x * 7, 350 + point.y * 10};
}

void press(dashboard::Position point, uint32_t hold = 85) {
  drawCalls.clear();
  const auto pos = raw(point);
  simulatedTouchX = pos.x;
  simulatedTouchY = pos.y;
  simulatedTouchZ = 1200;
  advance(hold);
  simulatedTouchZ = 0;
  advance(100);
}

dashboard::Settings savedSettings() {
  using dashboard::SettingsRecord;
  assert(simulatedNvsLength == sizeof(SettingsRecord));
  SettingsRecord record{};
  std::memcpy(&record, simulatedNvs.data(), sizeof(record));
  return dashboard::decodeSettings(record);
}

void testRestoredSettings() {
  dashboard::Settings saved;
  saved.theme = dashboard::Theme::Racing;
  saved.night = true;
  saved.brightness = 60;
  saved.startup = false;
  std::array<dashboard::Position, 4> points{};
  for (size_t i = 0; i < points.size(); ++i) points[i] = raw(dashboard::kCalibrationTargets[i]);
  assert(dashboard::calibrate(points, saved.touch));
  const auto record = dashboard::encodeSettings(saved);
  std::memcpy(simulatedNvs.data(), &record, sizeof(record));
  simulatedNvsLength = sizeof(record);
  setup();
  drawCalls.clear();
  advance(1000);
  assert(drawCalls.empty());  // Stored startup setting suppresses the sweep.
  press({396, 299});
  assert(hasText("Racing") && hasText("60%") && hasText("ON") && hasText("OFF NEXT BOOT"));
  assert(simulatedNvsWrites == 0);
}

void testScreenFlow(bool failSave) {
  setup();
  assert(hasText("PC SMART DASHBOARD") && hasText("WAITING FOR DATA"));
  // An idle SPI bus or out-of-range result cannot open calibration.
  simulatedTouchZ = 4095;
  advance(1200);
  assert(!hasText("TOUCH CALIBRATION"));
  simulatedTouchZ = 0;
  advance(100);
  press({220, 142}, 1000);
  assert(hasText("TOUCH CALIBRATION"));
  for (auto point : dashboard::kCalibrationTargets) press(point);
  assert(hasText("HOME"));
  assert(simulatedNvsWrites == 0);
  advance(1300);
  assert(simulatedNvsWrites == 1 && savedSettings().touch.valid());

  press({180, 299});
  assert(hasText("FIRMWARE 1.1.0"));
  drawCalls.clear();
  Serial.queue("{\"cpu\":82,\"ram\":75,\"gpu\":93}\n{\"cpu\":12,\"ram\":25,\"gpu\":48}\n");
  advance(100);
  assert(hasText("82%") && hasText("75%") && hasText("12%") && hasText("25%"));
  assert(hasText("93%") && hasText("48%"));
  press({380, 204});
  assert(!hasText("82%") && hasText("12%"));
  assert(!hasText("93%") && hasText("48%"));
  drawCalls.clear();
  Serial.queue("{\"cpu\":101,\"ram\":90}\n");
  advance(100);
  assert(hasText("DATA ERROR") && !hasText("101%") && !hasText("90%"));

  press({396, 299});
  assert(hasText("Sport"));
  press({80, 63});
  assert(hasText("Racing"));
  press({80, 63});
  assert(hasText("Classic"));
  press({295, 63});
  press({94, 108});
  press({350, 108});
  assert(hasText("80%") && hasText("ON") && hasText("OFF NEXT BOOT"));
  press({94, 198});
  press({350, 198});
  press({240, 242});
  assert(hasText("AUTO POWER OFF") && hasText("AUTO WAKE") && hasText("30 s"));
  assert(simulatedNvsWrites == 1);  // Changes are coalesced until quiet.
  simulatedNvsWritable = !failSave;
  advance(1300);
  assert(simulatedNvsWrites == 2);
  if (failSave) {
    assert(hasText("SAVE FAILED"));
    assert(savedSettings().theme == dashboard::Theme::Sport);
    advance(5000);
    assert(simulatedNvsWrites == 2);
    return;
  }
  const auto settings = savedSettings();
  assert(settings.theme == dashboard::Theme::Classic && settings.night && !settings.startup);

  assert(!settings.power.autoOff && !settings.power.autoWake && settings.power.seconds() == 30);

  press({360, 153});
  assert(!hasText("HOME"));  // A tap must not reset settings.
  press({360, 153}, 1000);
  assert(hasText("HOME"));
  advance(1300);
  const auto reset = savedSettings();
  assert(simulatedNvsWrites == 3 && !reset.touch.valid() && reset.startup && reset.brightness == 100);
}

}  // namespace

int main(int argc, char** argv) {
  const std::string_view mode = argc > 1 ? argv[1] : "";
  if (mode == "restore") testRestoredSettings();
  else testScreenFlow(mode == "failed-save");
  std::puts("Dashboard v1 integration passed");
}
