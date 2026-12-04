#pragma once

#include <cstdint>

inline uint32_t simulatedMicros = 0;
inline uint32_t micros() { return simulatedMicros; }

struct FakeEsp {
  uint32_t getPsramSize() const { return 0; }
};

inline FakeEsp ESP;
