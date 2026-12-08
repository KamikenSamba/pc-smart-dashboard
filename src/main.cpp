#include <Arduino.h>

#include "telemetry_receiver.h"
#include "display_power.h"

#ifdef DASHBOARD_BAR_UI
#include "dashboard_display.h"
namespace display = dashboard_display;
#else
#include "gauge_display.h"
#include "shortcut_deck.h"
namespace display = gauge_display;
#endif

constexpr size_t kSerialBytesPerLoop = 128;
#ifdef DASHBOARD_BAR_UI
constexpr TelemetryReceiver::ControlHandler kControlHandler = nullptr;
display_power::Controller barPower;
constexpr display_power::Settings kBarPowerSettings{};
#else
constexpr auto kControlHandler = dashboard::receiveShortcutFrame;
#endif

void setup() {
  Serial.begin(115200);
  display::begin();
#ifdef DASHBOARD_BAR_UI
  barPower.begin(millis());
#endif
}

void loop() {
  const uint32_t now = millis();
  static TelemetryReceiver receiver(now);
  receiver.updateTimeout(now);

  // Limit work per pass so a continuous stream cannot starve the timeout check.
#ifdef DASHBOARD_BAR_UI
  bool receivedSample = false;
#endif
  for (size_t count = 0; count < kSerialBytesPerLoop; ++count) {
    const int byte = Serial.read();
    if (byte < 0) {
      break;
    }
    if (receiver.consume(static_cast<char>(byte), now, kControlHandler)) {
#ifdef DASHBOARD_BAR_UI
      receivedSample = true;
      barPower.received(now);
#else
      display::updateUsage(receiver.latest(), now);
#endif
    }
  }
#ifdef DASHBOARD_BAR_UI
  if (receivedSample) {
    display::updateUsage(receiver.latest());
  }
  const auto power = barPower.tick(now, kBarPowerSettings);
  if (power != display_power::Transition::None) {
    digitalWrite(display_power::kBacklightPin, power == display_power::Transition::On ? HIGH : LOW);
  }
#endif
  display::updateLinkStatus(receiver.status());
#ifndef DASHBOARD_BAR_UI
  display::tick(now);
#endif
}
