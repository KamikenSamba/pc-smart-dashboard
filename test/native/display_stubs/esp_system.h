#pragma once

enum esp_reset_reason_t { ESP_RST_UNKNOWN, ESP_RST_POWERON, ESP_RST_SW };
inline esp_reset_reason_t simulatedResetReason = ESP_RST_POWERON;
inline esp_reset_reason_t esp_reset_reason() { return simulatedResetReason; }
