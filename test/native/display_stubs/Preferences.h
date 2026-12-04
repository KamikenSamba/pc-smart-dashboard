#pragma once

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>

inline std::array<uint8_t, 32> simulatedNvs{};
inline size_t simulatedNvsLength = 0;
inline size_t simulatedNvsWrites = 0;
inline bool simulatedNvsWritable = true;

class Preferences {
 public:
  bool begin(const char* ns, bool readonly) {
    assert(std::strcmp(ns, "pcdash") == 0 && !readonly);
    return true;
  }
  size_t getBytesLength(const char*) { return simulatedNvsLength; }
  size_t getBytes(const char*, void* bytes, size_t size) {
    assert(size == simulatedNvsLength);
    std::memcpy(bytes, simulatedNvs.data(), size);
    return size;
  }
  size_t putBytes(const char*, const void* bytes, size_t size) {
    ++simulatedNvsWrites;
    if (!simulatedNvsWritable) return 0;
    assert(size <= simulatedNvs.size());
    std::memcpy(simulatedNvs.data(), bytes, size);
    simulatedNvsLength = size;
    return size;
  }
};
