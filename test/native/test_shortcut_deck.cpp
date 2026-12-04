#include "dashboard_model.h"
#include "shortcut_deck.h"

#include <Arduino.h>
#include <Preferences.h>
#include <TFT_eSPI.h>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string_view>

void setup();
void loop();

namespace {

constexpr auto session = "0123456789abcdef";
constexpr auto replacement = "0011223344556677";

dashboard::Position raw(dashboard::Position point) {
  return {300 + point.x * 7, 350 + point.y * 10};
}

void advance(uint32_t ms) {
  for (uint32_t i = 0; i < ms; i += 25) {
    simulatedMicros += 25000;
    loop();
  }
}

void press(dashboard::Position point, uint32_t hold = 85) {
  const auto touch = raw(point);
  simulatedTouchX = touch.x;
  simulatedTouchY = touch.y;
  simulatedTouchZ = 1200;
  advance(hold);
  simulatedTouchZ = 0;
  advance(100);
}

bool hasText(std::string_view expected) {
  return std::any_of(drawCalls.begin(), drawCalls.end(), [=](const DrawCall& call) {
    return call.kind == DrawKind::Text && call.text == expected;
  });
}

void inject(const char* kind, const char* fields, const char* token = session) {
  char line[240];
  std::snprintf(line, sizeof(line), "{\"type\":\"%s\",\"session\":\"%s\"%s}\n", kind, token, fields);
  Serial.queue(line);
}

void connect(const char* token = session) {
  Serial.queue("{\"cpu\":20,\"ram\":30}\n");
  inject("shortcut_offer", ",\"pages\":2", token);
  advance(100);
}

JsonDocument takeOutput() {
  JsonDocument result;
  assert(!deserializeJson(result, Serial.output));
  assert(std::count(Serial.output.begin(), Serial.output.end(), '\n') == 1);
  Serial.output.clear();
  return result;
}

void saveCalibration() {
  dashboard::Settings settings;
  settings.startup = false;
  std::array<dashboard::Position, 4> points{};
  for (size_t i = 0; i < points.size(); ++i) points[i] = raw(dashboard::kCalibrationTargets[i]);
  assert(dashboard::calibrate(points, settings.touch));
  const auto record = dashboard::encodeSettings(settings);
  std::memcpy(simulatedNvs.data(), &record, sizeof(record));
  simulatedNvsLength = sizeof(record);
}

void testHome() {
  using dashboard::Screen;
  saveCalibration();
  setup();
  advance(100);
  assert(hasText("HOME") && Serial.output.empty());

  Serial.queue("{\"cpu\":20,\"ram\":30}\n");
  advance(100);
  assert(takeOutput()["type"] == "shortcut_hello");
  inject("shortcut_offer", ",\"pages\":2,\"home\":true");
  advance(100);
  assert(takeOutput()["page"] == dashboard::kHomePage);
  inject("shortcut_slot", ",\"page\":8,\"slot\":0,\"id\":\"volume\",\"label\":\"Volume Up\","
                         "\"icon\":3,\"color\":349245,\"hold\":false");
  inject("shortcut_end", ",\"page\":8,\"mask\":3");
  advance(75);
  press({60, 246});
  assert(!dashboard::shortcuts.loaded(Screen::Home) && Serial.output.empty());

  inject("shortcut_end", ",\"page\":8,\"mask\":1");
  advance(150);
  assert(dashboard::shortcuts.loaded(Screen::Home) && hasText("Volume Up"));
  drawCalls.clear();
  press({60, 246});
  assert(hasText("RUNNING"));
  const auto first = takeOutput();
  assert(first["type"] == "shortcut_press" && first["id"] == "volume");
  assert(std::none_of(drawCalls.begin(), drawCalls.end(), [](const DrawCall& call) {
    return call.kind == DrawKind::Screen || call.kind == DrawKind::Arc;
  }));

  press({300, 300});
  assert(takeOutput()["page"] == 0);
  inject("shortcut_slot", ",\"page\":0,\"slot\":0,\"id\":\"volume\",\"label\":\"Volume Up\","
                         "\"icon\":3,\"color\":349245,\"hold\":false");
  inject("shortcut_end", ",\"page\":0,\"mask\":1,\"name\":\"GENERAL\"");
  advance(150);
  assert(hasText("1 / 2  GENERAL"));
  press({60, 70});
  assert(Serial.output.empty());  // The HOME request is still pending.

  char result[80];
  std::snprintf(result, sizeof(result), ",\"request\":\"%s\",\"status\":\"ok\"", first["request"].as<const char*>());
  inject("shortcut_result", result);
  advance(100);
  drawCalls.clear();
  press({65, 300});
  assert(hasText("HOME") && hasText("OK"));
  assert(Serial.output.empty());  // The previously loaded layout is retained.

  inject("shortcut_offer", ",\"pages\":2,\"home\":true", replacement);
  advance(100);
  const auto reload = takeOutput();
  assert(reload["session"] == replacement && reload["page"] == dashboard::kHomePage);
  inject("shortcut_end", ",\"page\":8,\"mask\":0");
  inject("shortcut_result", result);
  advance(100);
  press({60, 246});
  assert(!dashboard::shortcuts.loaded(Screen::Home) && Serial.output.empty());

  inject("shortcut_slot", ",\"page\":8,\"slot\":0,\"id\":\"lock\",\"label\":\"Lock\","
                         "\"icon\":8,\"color\":349245,\"hold\":true", replacement);
  inject("shortcut_end", ",\"page\":8,\"mask\":1", replacement);
  Serial.queue("{\"cpu\":20,\"ram\":30}\n");
  advance(150);
  press({60, 246});
  assert(hasText("HOLD TO RUN") && Serial.output.empty());
  drawCalls.clear();
  press({60, 246}, 1050);
  const auto lock = takeOutput();
  assert(lock["id"] == "lock" && lock["hold"].as<bool>() && !hasText("TOUCH CALIBRATION"));

  // The shortcut lease expires even while the legacy CPU/RAM stream continues.
  for (int i = 0; i < 4; ++i) {
    Serial.queue("{\"cpu\":20,\"ram\":30}\n");
    advance(925);
  }
  assert(!dashboard::shortcuts.online() && !dashboard::shortcuts.loaded(Screen::Home));
  Serial.output.clear();  // The next HOME hello is allowed, but no request may replay.
  press({60, 246});
  assert(Serial.output.find("shortcut_press") == std::string::npos);
  std::puts("HOME shortcuts: prefetch, partial layout, named page, shared busy/result, hold and stale session passed");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && std::string_view(argv[1]) == "home") {
    testHome();
    return 0;
  }
  saveCalibration();
  setup();
  advance(100);
  press({300, 300});
  assert(hasText("SHORTCUT") && hasText("SHORTCUTS OFFLINE"));
  press({60, 70});
  assert(Serial.output.empty());

  Serial.queue("{\"cpu\":20,\"ram\":30}\n");
  advance(100);
  assert(takeOutput()["type"] == "shortcut_hello");

  Serial.capacity = 0;
  connect();
  assert(Serial.output.empty());
  Serial.capacity = 128;
  advance(50);
  assert(takeOutput()["page"].as<int>() == 0);

  inject("shortcut_slot", ",\"page\":0,\"slot\":0,\"id\":\"volume\",\"label\":\"Volume Up\","
                         "\"icon\":3,\"color\":349245,\"hold\":false");
  inject("shortcut_slot", ",\"page\":0,\"slot\":1,\"id\":\"lock\",\"label\":\"Lock\","
                         "\"icon\":8,\"color\":12149767,\"hold\":true");
  inject("shortcut_end", ",\"page\":0,\"mask\":3", replacement);
  advance(75);
  assert(!dashboard::shortcuts.loaded());
  inject("shortcut_end", ",\"page\":0,\"mask\":3");
  advance(100);
  assert(dashboard::shortcuts.loaded() && hasText("Volume Up") && hasText("Lock"));

  drawCalls.clear();
  press({60, 70});
  assert(hasText("1 / 2  RUNNING"));
  const auto first = takeOutput();
  assert(first["id"] == "volume" && !first["hold"].as<bool>());
  char result[80];
  std::snprintf(result, sizeof(result), ",\"request\":\"%s\",\"status\":\"ok\"", first["request"].as<const char*>());
  inject("shortcut_result", result, replacement);
  advance(50);
  assert(dashboard::shortcuts.feedback() == dashboard::ShortcutFeedback::Pending);
  press({60, 70});
  assert(Serial.output.empty());
  inject("shortcut_result", result);
  advance(50);
  assert(hasText("1 / 2  OK"));

  press({170, 70});
  assert(hasText("1 / 2  HOLD TO RUN") && Serial.output.empty());
  connect();
  press({170, 70}, 1150);
  const auto lock = takeOutput();
  assert(lock["id"] == "lock" && lock["hold"].as<bool>() && lock["request"] != first["request"]);
  advance(1150);
  connect();
  advance(1200);
  assert(hasText("1 / 2  NO REPLY") && Serial.output.empty());

  connect();
  advance(100);
  press({435, 245});
  assert(takeOutput()["page"].as<int>() == 1);
  inject("shortcut_end", ",\"page\":1,\"mask\":0");
  advance(100);
  assert(hasText("2 / 2  "));

  drawCalls.clear();
  for (int i = 0; i < 6; ++i) {
    inject("shortcut_offer", ",\"pages\":2");
    advance(925);
  }
  // Control traffic never substitutes for a valid CPU/RAM frame.
  assert(hasText("NO SIGNAL") && hasText("SHORTCUTS OFFLINE"));
  press({60, 70});
  assert(Serial.output.empty());
  connect(replacement);
  assert(takeOutput()["session"] == replacement);
  inject("shortcut_end", ",\"page\":0,\"mask\":0", replacement);
  advance(100);
  assert(hasText("1 / 2  ") && !hasText("DATA ERROR"));
  press({65, 300});
  assert(hasText("HOME") && Serial.output.empty());
  drawCalls.clear();
  inject("shortcut_offer", ",\"pages\":2", replacement);
  advance(100);
  assert(drawCalls.empty() && Serial.output.empty());
  std::puts("Shortcut deck: disabled/link, page, gesture, result, timeout, reconnect passed");
}
