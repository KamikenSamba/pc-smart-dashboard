#include "dashboard_model.h"

#include <cassert>
#include <cstdio>
#include <limits>

using namespace dashboard;

int main() {
  Calibration touch{};
  assert(!touch.valid());
  const std::array<Position, 4> corners{{{3500, 400}, {3500, 3600}, {450, 3600}, {450, 400}}};
  assert(calibrate(corners, touch) && touch.swapped);
  for (size_t i = 0; i < corners.size(); ++i) {
    const auto point = touch.map(corners[i]);
    assert(point.x == kCalibrationTargets[i].x && point.y == kCalibrationTargets[i].y);
  }
  auto wrong = corners;
  wrong[0] = wrong[2];
  assert(!calibrate(wrong, touch));
  assert(touch.valid());

  TouchTracker events;
  const TouchInput pressed{true, {1600, 2000}};
  assert(events.sample(pressed, 1500).gesture == Gesture::None);
  assert(events.sample(pressed, 2500).gesture == Gesture::None);
  events.sample({}, 2550);
  events.sample(pressed, 2575);  // Boot release bounce must not arm input.
  events.sample({}, 2625);
  events.sample({}, 2650);
  events.sample(pressed, 2700);
  events.sample({}, 2720);  // A short pulse is ignored.
  events.sample(pressed, 2800);
  events.sample(pressed, 2850);
  events.sample({}, 2860);
  events.sample(pressed, 2880);  // A brief release does not produce an extra tap.
  events.sample({}, 2890);
  assert(events.sample({}, 2935).gesture == Gesture::Tap);
  assert(events.sample({}, 2950).gesture == Gesture::None);
  events.sample(pressed, 3000);
  events.sample(pressed, 3050);
  assert(events.sample(pressed, 3900).gesture == Gesture::Hold);
  assert(events.sample(pressed, 4850).gesture == Gesture::None);
  events.sample({}, 4900);
  assert(events.sample({}, 4950).gesture == Gesture::None);

  assert(hitTest(Screen::Home, {180, 298}, Gesture::Tap) == Action::Status);
  assert(hitTest(Screen::Home, {299, 298}, Gesture::Tap) == Action::Shortcut);
  assert(hitTest(Screen::Status, {380, 222}, Gesture::Tap) == Action::ResetPeaks);
  assert(hitTest(Screen::Settings, {360, 153}, Gesture::Tap) == Action::None);
  assert(hitTest(Screen::Settings, {360, 153}, Gesture::Hold) == Action::ResetSettings);

  Settings settings;
  settings.touch = touch;
  assert(changeSetting(settings, Action::Theme));
  assert(changeSetting(settings, Action::Dimmer));
  assert(changeSetting(settings, Action::Night));
  assert(changeSetting(settings, Action::Startup));
  const Settings decoded = decodeSettings(encodeSettings(settings));
  assert(decoded.theme == Theme::Racing && decoded.brightness == 80 && decoded.touch.swapped);
  assert(!decoded.startup && decoded.night && displayBrightness(decoded) == 35);
  auto legacy = encodeSettings(settings);
  legacy.version = 0x50434401;
  legacy.flags &= 15;
  legacy.timeout = 0;
  const Settings upgraded = decodeSettings(legacy);
  assert(upgraded.theme == Theme::Racing && upgraded.brightness == 80 && upgraded.touch.swapped);
  assert(!upgraded.startup && upgraded.night);
  assert(upgraded.power.autoOff && upgraded.power.autoWake && upgraded.power.seconds() == 10);
  assert(changeSetting(settings, Action::AutoOff));
  assert(changeSetting(settings, Action::AutoWake));
  assert(changeSetting(settings, Action::IdleTimeout));
  const Settings savedPower = decodeSettings(encodeSettings(settings));
  assert(!savedPower.power.autoOff && !savedPower.power.autoWake && savedPower.power.seconds() == 30);
  auto bad = encodeSettings(settings);
  bad.brightness = 1;
  assert(decodeSettings(bad).brightness == 100 && !decodeSettings(bad).touch.valid());
  bad = encodeSettings(settings);
  bad.left = bad.right;
  assert(!decodeSettings(bad).touch.valid() && decodeSettings(bad).theme == Theme::Sport);

  Readings readings;
  constexpr auto beforeWrap = std::numeric_limits<uint32_t>::max() - 499;
  readings.accept({80, 65}, beforeWrap - 50);
  readings.accept({15, 20}, beforeWrap);
  assert(readings.hasSample && readings.peak.cpu == 80 && readings.peak.ram == 65);
  assert(uint32_t{500} - readings.lastValidAt == 1000);
  readings.resetPeaks();
  assert(readings.peak.cpu == 15 && readings.peak.ram == 20);
  std::puts("Dashboard model: calibration, gestures, settings and peaks passed");
}
