#pragma once

#include <array>
#include <cstdint>

namespace display_power {

constexpr int kBacklightPin = 27;
constexpr std::array<uint8_t, 4> kTimeoutSeconds{{5, 10, 30, 60}};

struct Settings {
  bool autoOff = true;
  bool autoWake = true;
  uint8_t timeout = 1;

  uint8_t seconds() const { return kTimeoutSeconds[timeout]; }
};

enum class Transition { None, Off, On };

class Controller {
 public:
  void begin(uint32_t now) { idleSince_ = now; }
  bool lit() const { return lit_; }

  void received(uint32_t now) {
    idleSince_ = now;
    fresh_ = true;
  }

  Transition tick(uint32_t now, const Settings& settings) {
    const bool receivedFrame = fresh_;
    fresh_ = false;
    if (!lit_) {
      if (settings.autoWake && receivedFrame) return manualWake(now);
    } else if (settings.autoOff &&
               now - idleSince_ >= uint32_t(settings.seconds()) * 1000) {
      lit_ = false;
      return Transition::Off;
    }
    return Transition::None;
  }

  Transition manualWake(uint32_t now) {
    if (lit_) return Transition::None;
    lit_ = true;
    idleSince_ = now;
    return Transition::On;
  }

 private:
  uint32_t idleSince_ = 0;
  bool lit_ = true;
  bool fresh_ = false;
};

}  // namespace display_power
