#include <Arduino.h>

#include "telemetry_receiver.h"

#ifdef DASHBOARD_BAR_UI
#include "dashboard_display.h"
namespace display = dashboard_display;
#else
#include "gauge_display.h"
namespace display = gauge_display;
#endif

constexpr size_t kSerialBytesPerLoop = 128;

void setup() {
  Serial.begin(115200);
  display::begin();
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
    if (receiver.consume(static_cast<char>(byte), now)) {
#ifdef DASHBOARD_BAR_UI
      receivedSample = true;
#else
      display::updateUsage(receiver.latest(), now);
#endif
    }
  }
#ifdef DASHBOARD_BAR_UI
  if (receivedSample) {
    display::updateUsage(receiver.latest());
  }
#endif
  display::updateLinkStatus(receiver.status());
#ifndef DASHBOARD_BAR_UI
  display::tick(now);
#endif
}
