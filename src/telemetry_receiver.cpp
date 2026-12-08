#include "telemetry_receiver.h"

namespace {

class FrameReader {
 public:
  FrameReader(const char* data, size_t length) : next_(data), end_(data + length) {}

  int read() {
    return next_ == end_ ? -1 : static_cast<unsigned char>(*next_++);
  }

  size_t readBytes(char* buffer, size_t length) {
    size_t count = 0;
    while (count < length && next_ != end_) {
      buffer[count++] = *next_++;
    }
    return count;
  }

  // ArduinoJson stops at the closing brace. Require a single object per line.
  bool hasOnlyTrailingWhitespace() const {
    for (const char* byte = next_; byte != end_; ++byte) {
      if (*byte != ' ' && *byte != '\t' && *byte != '\r') {
        return false;
      }
    }
    return true;
  }

 private:
  const char* next_;
  const char* end_;
};

std::optional<float> readNumber(JsonVariantConst field, float minimum, float maximum) {
  // is<double>() accepts integers and decimals. Missing keys and null fail it.
  if (!field.is<double>()) {
    return std::nullopt;
  }
  const double value = field.as<double>();
  if (!(value >= minimum && value <= maximum)) {
    return std::nullopt;
  }
  return static_cast<float>(value);
}

std::optional<VramUsage> readVram(JsonObjectConst object) {
  const auto used = object["vram_used"];
  const auto total = object["vram_total"];
  if (!used.is<uint32_t>() || !total.is<uint32_t>()) return std::nullopt;
  const auto usedMiB = used.as<uint32_t>();
  const auto totalMiB = total.as<uint32_t>();
  if (totalMiB == 0 || totalMiB > 1048576 || usedMiB > totalMiB) return std::nullopt;
  return VramUsage{usedMiB, totalMiB};
}

bool isShortcutControl(JsonObjectConst object) {
  const auto type = object["type"].as<JsonString>();
  return type == "shortcut_offer" || type == "shortcut_slot" ||
         type == "shortcut_end" || type == "shortcut_result";
}

}  // namespace

bool TelemetryReceiver::consume(char byte, uint32_t now, ControlHandler control) {
  if (byte != '\n') {
    if (!discarding_) {
      if (frameSize_ == sizeof(frame_) || byte == '\0') {
        discarding_ = true;
        rejectFrame();
      } else {
        frame_[frameSize_++] = byte;
      }
    }
    return false;
  }

  const size_t length = frameSize_;
  frameSize_ = 0;
  if (discarding_) {
    discarding_ = false;
    return false;
  }

  FrameReader input(frame_, length);
  JsonDocument doc;
  if (!deserializeJson(doc, input) &&
      input.hasOnlyTrailingWhitespace()) {
    const auto object = doc.as<JsonObjectConst>();
    const auto cpu = readNumber(object["cpu"], 0, 100);
    const auto ram = readNumber(object["ram"], 0, 100);
    if (cpu && ram) {
      latest_ = {*cpu, *ram, readNumber(object["gpu"], 0, 100),
                 readNumber(object["gpu_temp"], -50, 150), readVram(object),
                 readNumber(object["cpu_temp"], -50, 150)};
      lastValidAt_ = now;
      status_ = LinkStatus::Connected;
      return true;
    }
    if (isShortcutControl(object) && object["cpu"].isUnbound() &&
        object["ram"].isUnbound()) {
      if (control) control(object, now);
      return false;
    }
  }
  rejectFrame();
  return false;
}

void TelemetryReceiver::updateTimeout(uint32_t now) {
  // Unsigned subtraction also works across the millis() rollover.
  if (now - lastValidAt_ >= kTimeoutMs) {
    status_ = LinkStatus::NoSignal;
  }
}

void TelemetryReceiver::rejectFrame() {
  // Once timed out, only a valid frame can restore the link.
  if (status_ != LinkStatus::NoSignal) {
    status_ = LinkStatus::DataError;
  }
}
