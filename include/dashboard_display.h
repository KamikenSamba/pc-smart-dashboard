#pragma once

#include "telemetry_receiver.h"

namespace dashboard_display {

void begin();
void updateUsage(const UsageSample& sample);
void updateLinkStatus(LinkStatus status);

}  // namespace dashboard_display
