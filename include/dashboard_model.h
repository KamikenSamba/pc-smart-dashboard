#pragma once

#include "telemetry_receiver.h"
#include "display_power.h"

#include <array>
#include <cstdint>

namespace dashboard {

constexpr int kWidth = 480;
constexpr int kHeight = 320;
constexpr int kNavTop = 276;
constexpr char kFirmwareVersion[] = "1.1.0";

struct Position { int x = 0; int y = 0; };
struct Area {
  int x, y, width, height;
  bool contains(Position point) const;
};

enum class Screen { Home, Status, Shortcut, Settings, Calibrate };
enum class Theme : uint8_t { Sport, Racing, Classic };
enum class Action {
  None, Home, Status, Shortcut, Settings, ResetPeaks, Theme, Dimmer, Brighter,
  Night, Startup, Calibrate, ResetSettings, AutoOff, AutoWake, IdleTimeout,
};
enum class Gesture { None, Tap, Hold };

constexpr std::array<Area, 4> kTabs{{{8, kNavTop, 113, 42}, {125, kNavTop, 113, 42},
                                    {242, kNavTop, 113, 42}, {359, kNavTop, 113, 42}}};
constexpr std::array<Area, 10> kSettingsButtons{{{12, 43, 222, 40}, {246, 43, 108, 40},
    {360, 43, 108, 40}, {12, 88, 222, 40}, {246, 88, 222, 40},
    {12, 133, 222, 40}, {246, 133, 222, 40}, {12, 178, 222, 40},
    {246, 178, 222, 40}, {12, 223, 456, 40}}};
constexpr size_t kResetSettingsIndex = 6;
constexpr Area kResetPeaks{305, 181, 163, 45};

struct TouchInput { bool pressed = false; Position raw{}; };
struct TouchEvent { Gesture gesture = Gesture::None; Position raw{}; };

class TouchTracker {
 public:
  TouchEvent sample(TouchInput input, uint32_t now);

 private:
  enum class Phase { Unarmed, Idle, Down, Pressed, Up };
  Phase phase_ = Phase::Unarmed;
  Position anchor_{};
  uint32_t edgeAt_ = 0;
  uint32_t downAt_ = 0;
  bool consumed_ = false;
};

constexpr std::array<Position, 4> kCalibrationTargets{{{34, 56}, {445, 56},
                                                       {445, 281}, {34, 281}}};

struct Calibration {
  int16_t left = 0;
  int16_t right = 0;
  int16_t top = 0;
  int16_t bottom = 0;
  bool swapped = false;
  bool valid() const;
  Position map(Position raw) const;
};

bool calibrate(const std::array<Position, 4>& samples, Calibration& result);
Action hitTest(Screen screen, Position point, Gesture gesture);

struct Settings {
  Calibration touch{};
  Theme theme = Theme::Sport;
  uint8_t brightness = 100;
  bool night = false;
  bool startup = true;
  display_power::Settings power{};
};

struct SettingsRecord {
  uint32_t version;
  int16_t left, right, top, bottom;
  uint8_t theme, brightness, flags, timeout;
};
static_assert(sizeof(SettingsRecord) == 16, "NVS layout must stay fixed");

SettingsRecord encodeSettings(const Settings& settings);
Settings decodeSettings(const SettingsRecord& record);
bool changeSetting(Settings& settings, Action action);
uint8_t displayBrightness(const Settings& settings);

struct Readings {
  UsageSample latest{};
  UsageSample peak{};
  uint32_t lastValidAt = 0;
  bool hasSample = false;
  void accept(const UsageSample& sample, uint32_t now);
  void resetPeaks() { peak = latest; }
};

}  // namespace dashboard
