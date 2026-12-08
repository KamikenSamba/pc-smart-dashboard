#include "dashboard_model.h"

#include <algorithm>
#include <cstdlib>

namespace dashboard {
namespace {

constexpr uint32_t kDebounceMs = 45;
constexpr uint32_t kHoldMs = 900;
constexpr int kMaxRawMotion = 190;
constexpr int kMinAxisSpan = 700;
constexpr uint32_t kLegacySettingsVersion = 0x50434401;
constexpr uint32_t kSettingsVersion = 0x50434402;
constexpr uint8_t kNightBit = 1;
constexpr uint8_t kStartupBit = 2;
constexpr uint8_t kCalibratedBit = 4;
constexpr uint8_t kSwappedBit = 8;
constexpr uint8_t kAutoOffBit = 16;
constexpr uint8_t kAutoWakeBit = 32;

bool drifted(Position from, Position to) {
  return std::abs(from.x - to.x) > kMaxRawMotion || std::abs(from.y - to.y) > kMaxRawMotion;
}

int rawAxis(Position point, bool y) { return y ? point.y : point.x; }

bool validAxis(int a, int b) {
  return a > 0 && a < 4095 && b > 0 && b < 4095 && std::abs(a - b) >= kMinAxisSpan;
}

int screenAxis(int raw, int a, int b, int innerStart, int innerEnd, int length) {
  return std::clamp(innerStart + (raw - a) * (innerEnd - innerStart) / (b - a), 0, length - 1);
}

}  // namespace

bool Area::contains(Position point) const {
  return point.x >= x && point.x < x + width && point.y >= y && point.y < y + height;
}

TouchEvent TouchTracker::sample(TouchInput input, uint32_t now) {
  switch (phase_) {
    case Phase::Unarmed:
      if (input.pressed) {
        edgeAt_ = now;
      } else if (now - edgeAt_ >= kDebounceMs) {
        phase_ = Phase::Idle;
      }
      break;
    case Phase::Idle:
      if (input.pressed) {
        anchor_ = input.raw;
        downAt_ = now;
        consumed_ = false;
        phase_ = Phase::Down;
      }
      break;
    case Phase::Down:
      if (!input.pressed) {
        phase_ = Phase::Idle;
      } else if (drifted(anchor_, input.raw)) {
        anchor_ = input.raw;
        downAt_ = now;
      } else if (now - downAt_ >= kDebounceMs) {
        phase_ = Phase::Pressed;
      }
      break;
    case Phase::Pressed:
      if (!input.pressed) {
        edgeAt_ = now;
        phase_ = Phase::Up;
      } else if (drifted(anchor_, input.raw)) {
        consumed_ = true;
      } else if (!consumed_ && now - downAt_ >= kHoldMs) {
        consumed_ = true;
        return {Gesture::Hold, anchor_};
      }
      break;
    case Phase::Up:
      if (input.pressed) {
        phase_ = Phase::Pressed;
        consumed_ |= drifted(anchor_, input.raw);
      } else if (now - edgeAt_ >= kDebounceMs) {
        phase_ = Phase::Idle;
        if (!consumed_) {
          return {Gesture::Tap, anchor_};
        }
      }
      break;
  }
  return {};
}

bool Calibration::valid() const {
  return validAxis(left, right) && validAxis(top, bottom);
}

Position Calibration::map(Position raw) const {
  if (!valid()) {
    return {-1, -1};
  }
  return {screenAxis(rawAxis(raw, swapped), left, right, kCalibrationTargets[0].x,
                     kCalibrationTargets[1].x, kWidth),
          screenAxis(rawAxis(raw, !swapped), top, bottom, kCalibrationTargets[0].y,
                     kCalibrationTargets[2].y, kHeight)};
}

bool calibrate(const std::array<Position, 4>& p, Calibration& result) {
  const auto mean = [&](size_t a, size_t b, bool y) {
    return static_cast<int16_t>((rawAxis(p[a], y) + rawAxis(p[b], y)) / 2);
  };
  const bool swapped = std::abs(mean(1, 2, true) - mean(0, 3, true)) >
                       std::abs(mean(1, 2, false) - mean(0, 3, false));
  const Calibration candidate{mean(0, 3, swapped), mean(1, 2, swapped),
                              mean(0, 1, !swapped), mean(2, 3, !swapped), swapped};
  if (!candidate.valid()) {
    return false;
  }
  for (size_t i = 0; i < p.size(); ++i) {
    const auto mapped = candidate.map(p[i]);
    if (std::abs(mapped.x - kCalibrationTargets[i].x) > 24 ||
        std::abs(mapped.y - kCalibrationTargets[i].y) > 24) {
      return false;
    }
  }
  result = candidate;
  return true;
}

Action hitTest(Screen screen, Position point, Gesture gesture) {
  if (gesture == Gesture::Hold) {
    return screen == Screen::Settings && kSettingsButtons[kResetSettingsIndex].contains(point)
               ? Action::ResetSettings : Action::None;
  }
  if (gesture != Gesture::Tap || screen == Screen::Calibrate) {
    return Action::None;
  }
  constexpr Action tabActions[]{Action::Home, Action::Status, Action::Shortcut, Action::Settings};
  for (size_t i = 0; i < kTabs.size(); ++i) {
    if (kTabs[i].contains(point)) {
      return tabActions[i];
    }
  }
  if (screen == Screen::Status && kResetPeaks.contains(point)) {
    return Action::ResetPeaks;
  }
  if (screen == Screen::Settings) {
    constexpr Action settingActions[]{Action::Theme, Action::Dimmer, Action::Brighter,
                                      Action::Night, Action::Startup, Action::Calibrate, Action::None,
                                      Action::AutoOff, Action::AutoWake, Action::IdleTimeout};
    for (size_t i = 0; i < kSettingsButtons.size(); ++i) {
      if (kSettingsButtons[i].contains(point)) {
        return settingActions[i];
      }
    }
  }
  return Action::None;
}

SettingsRecord encodeSettings(const Settings& s) {
  const bool calibrated = s.touch.valid();
  const uint8_t flags = (s.night ? kNightBit : 0) | (s.startup ? kStartupBit : 0) |
                        (calibrated ? kCalibratedBit : 0) |
                        (calibrated && s.touch.swapped ? kSwappedBit : 0) |
                        (s.power.autoOff ? kAutoOffBit : 0) | (s.power.autoWake ? kAutoWakeBit : 0);
  const Calibration touch = calibrated ? s.touch : Calibration{};
  return {kSettingsVersion, touch.left, touch.right, touch.top, touch.bottom,
          static_cast<uint8_t>(s.theme), s.brightness, flags, s.power.timeout};
}

Settings decodeSettings(const SettingsRecord& r) {
  const bool legacy = r.version == kLegacySettingsVersion;
  if ((!legacy && r.version != kSettingsVersion) ||
      (legacy ? (r.timeout != 0 || r.flags > 15)
              : (r.timeout >= display_power::kTimeoutSeconds.size() || r.flags > 63)) ||
      r.theme > static_cast<uint8_t>(Theme::Classic) || r.brightness < 20 ||
      r.brightness > 100 || r.brightness % 20 != 0) {
    return {};
  }
  Settings result;
  if (r.flags & kCalibratedBit) {
    const Calibration touch{r.left, r.right, r.top, r.bottom, bool(r.flags & kSwappedBit)};
    if (!touch.valid()) {
      return {};
    }
    result.touch = touch;
  }
  result.theme = static_cast<Theme>(r.theme);
  result.brightness = r.brightness;
  result.night = r.flags & kNightBit;
  result.startup = r.flags & kStartupBit;
  if (!legacy) {
    result.power = {bool(r.flags & kAutoOffBit), bool(r.flags & kAutoWakeBit), r.timeout};
  }
  return result;
}

bool changeSetting(Settings& s, Action action) {
  switch (action) {
    case Action::Theme: s.theme = static_cast<Theme>((static_cast<int>(s.theme) + 1) % 3); break;
    case Action::Dimmer:
      if (s.brightness == 20) return false;
      s.brightness -= 20;
      break;
    case Action::Brighter:
      if (s.brightness == 100) return false;
      s.brightness += 20;
      break;
    case Action::Night: s.night = !s.night; break;
    case Action::Startup: s.startup = !s.startup; break;
    case Action::AutoOff: s.power.autoOff = !s.power.autoOff; break;
    case Action::AutoWake: s.power.autoWake = !s.power.autoWake; break;
    case Action::IdleTimeout:
      s.power.timeout = (s.power.timeout + 1) % display_power::kTimeoutSeconds.size();
      break;
    case Action::ResetSettings: s = {}; break;
    default: return false;
  }
  return true;
}

uint8_t displayBrightness(const Settings& s) {
  return s.night ? std::min<uint8_t>(s.brightness, 35) : s.brightness;
}

void Readings::accept(const UsageSample& sample, uint32_t now) {
  latest = sample;
  peak.cpu = std::max(peak.cpu, sample.cpu);
  peak.ram = std::max(peak.ram, sample.ram);
  if (sample.gpu && (!peak.gpu || *sample.gpu > *peak.gpu)) peak.gpu = sample.gpu;
  lastValidAt = now;
  hasSample = true;
}

}  // namespace dashboard
