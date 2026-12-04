#include <Arduino.h>

#include "dashboard_display.h"
#include "telemetry_receiver.h"

constexpr size_t kSerialBytesPerLoop = 128;

void setup() {
  Serial.begin(115200);
  dashboard_display::begin();
}

void loop() {
  const uint32_t now = millis();
  static TelemetryReceiver receiver(now);
  receiver.updateTimeout(now);

  // Limit work per pass so a continuous stream cannot starve the timeout check.
  bool receivedSample = false;
  for (size_t count = 0; count < kSerialBytesPerLoop; ++count) {
    const int byte = Serial.read();
    if (byte < 0) {
      break;
    }
    if (receiver.consume(static_cast<char>(byte), now)) {
      receivedSample = true;
    }
  }
  if (receivedSample) {
    dashboard_display::updateUsage(receiver.latest());
  }
  dashboard_display::updateLinkStatus(receiver.status());
}
