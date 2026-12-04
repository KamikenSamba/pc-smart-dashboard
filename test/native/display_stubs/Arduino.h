#pragma once

#include <cassert>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>

inline uint32_t simulatedMicros = 0;
inline uint32_t micros() { return simulatedMicros; }
inline uint32_t millis() { return simulatedMicros / 1000; }

class FakeSerial {
 public:
  void begin(uint32_t baud) { assert(baud == 115200); }
  void queue(std::string_view bytes) { input_.insert(input_.end(), bytes.begin(), bytes.end()); }
  std::string output;
  int capacity = 128;
  int availableForWrite() const { return capacity; }
  size_t write(const uint8_t* data, size_t size) {
    assert(size <= static_cast<size_t>(capacity));
    output.append(reinterpret_cast<const char*>(data), size);
    return size;
  }
  int read() {
    if (input_.empty()) {
      return -1;
    }
    const int byte = static_cast<unsigned char>(input_.front());
    input_.pop_front();
    return byte;
  }

 private:
  std::deque<char> input_;
};

inline FakeSerial Serial;

struct FakeEsp {
  uint32_t getPsramSize() const { return 0; }
};

inline FakeEsp ESP;
