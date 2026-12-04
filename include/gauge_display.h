#pragma once

#include "telemetry_receiver.h"

namespace gauge_display {

void begin();
void updateUsage(const UsageSample& sample, uint32_t now);
void updateLinkStatus(LinkStatus status);
void tick(uint32_t now);

}  // namespace gauge_display
