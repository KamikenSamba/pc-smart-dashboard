#include "gauge_display.h"

#include <Arduino.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <esp_system.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#ifdef DASHBOARD_DIAGNOSTICS
#include <esp_heap_caps.h>
#endif

#include "dashboard_pages.h"
#include "shortcut_deck.h"
#include "gauge_motion.h"

namespace gauge_display {
namespace {

constexpr int kRotation = 1;
constexpr dashboard::Area kGpuValue{18, 40, 152, 48};
constexpr int kRailLeft = 20;
constexpr int kRailTop = 93;
constexpr int kRailHeight = 35;
constexpr int kSegmentCount = 20;
constexpr int kSegmentPitch = 22;
constexpr int kSegmentWidth = 19;
constexpr int kRailWidth = kSegmentCount * kSegmentPitch;
constexpr std::array<dashboard::Area, 5> kHomeCards{{
    {200, 41, 110, 44}, {318, 41, 154, 44}, {8, 158, 152, 56},
    {164, 158, 152, 56}, {320, 158, 152, 56}}};
static_assert(kGpuValue.y >= 35 && kGpuValue.y + kGpuValue.height < kRailTop);
static_assert(kGpuValue.x + kGpuValue.width < kHomeCards.front().x);
static_assert(kHomeCards[1].y + kHomeCards[1].height < kRailTop);
static_assert(kRailLeft + kRailWidth < dashboard::kWidth);
static_assert(kHomeCards.back().x + kHomeCards.back().width <= dashboard::kWidth);
static_assert(kHomeCards.back().y + kHomeCards.back().height < dashboard::homeShortcutArea(0).y);
static_assert(dashboard::homeShortcutArea(0).y + dashboard::homeShortcutArea(0).height < dashboard::kNavTop);
constexpr uint16_t kBackground = TFT_BLACK;
constexpr uint32_t kTouchPollMs = 22;
constexpr uint32_t kCalibrationTimeoutMs = 25000;
constexpr uint32_t kSaveQuietMs = 1200;

#ifdef DASHBOARD_DISABLE_STARTUP
constexpr bool kStartupEnabled = false;
#else
constexpr bool kStartupEnabled = true;
#endif

TFT_eSPI tft;
TFT_eSprite tile(&tft);
bool spriteReady = false;
gauge::NeedleMotion gpuMotion;
int filledPixels = 0;
float shownPosition = 0;
std::array<std::array<char, 25>, 6> shownReadouts{};
bool homeValuesDirty = true;
LinkStatus shownStatus = LinkStatus::Waiting;
gauge::FramePacer framePacer;
gauge::StartupSweep startup;
dashboard::Settings settings;
display_power::Controller power;
dashboard::Palette colors;
dashboard::Screen screen = dashboard::Screen::Home;
dashboard::Screen calibrationReturn = dashboard::Screen::Home;
dashboard::TouchTracker touch;
bool shortcutInputReady = false;
dashboard::Readings readings;
std::array<dashboard::Position, 4> calibrationSamples{};
size_t calibrationCorner = 0;
uint32_t calibrationAt = 0;
uint32_t lastTouchAt = 0;
uint32_t shownAge = 0;
bool statusValuesDirty = false;
bool ageDirty = false;
Preferences preferences;
dashboard::SettingsRecord saved{};
uint32_t settingsChangedAt = 0;
bool canSave = false;
bool savePending = false;
bool saveError = false;

template <typename Surface>
void centeredText(Surface& surface, const char* label, int x, int y,
                  uint16_t color, uint16_t background, int font, int size = 1) {
  surface.setTextDatum(MC_DATUM);
  surface.setTextSize(size);
  surface.setTextColor(color, background);
  surface.drawString(label, x, y, font);
}

uint16_t gaugeAccent() {
  return settings.theme == dashboard::Theme::Racing ? colors.ram : colors.cpu;
}

void followTelemetry(uint32_t now) {
  gpuMotion.setTarget(readings.latest.gpu.value_or(0), now);
}

bool drawRail(float position) {
  const int target = static_cast<int>(position * kRailWidth / 100.0f + 0.5f);
  if (target == filledPixels) return false;
  const int lower = std::min(target, filledPixels);
  const int upper = std::max(target, filledPixels);
  const bool growing = target > filledPixels;
  bool redrawn = false;
  tft.startWrite();
  for (int segment = lower / kSegmentPitch; segment < kSegmentCount; ++segment) {
    const int left = segment * kSegmentPitch;
    if (left >= upper) break;
    const int start = std::max(left, lower);
    const int end = std::min(left + kSegmentWidth, upper);
    if (start >= end) continue;
    const bool hot = segment * 100 >= gauge::kRedZone * kSegmentCount;
    const auto color = growing ? (hot ? colors.red : gaugeAccent()) : colors.face;
    tft.fillRect(kRailLeft + start, kRailTop, end - start, kRailHeight, color);
    redrawn = true;
  }
  tft.endWrite();
  filledPixels = target;
  return redrawn;
}

void drawHomeFace() {
  tft.drawLine(9, 112, kRailLeft - 3, kRailTop - 3, colors.rim);
  tft.drawFastHLine(kRailLeft - 3, kRailTop - 3, kRailWidth + 6, colors.rim);
  tft.drawFastHLine(kRailLeft - 3, kRailTop + kRailHeight + 2, kRailWidth + 6, colors.trim);
  tft.drawLine(kRailLeft + kRailWidth + 3, kRailTop - 3,
               dashboard::kWidth - 10, kRailTop + kRailHeight - 4, colors.rim);
  for (int segment = 0; segment < kSegmentCount; ++segment) {
    tft.fillRect(kRailLeft + segment * kSegmentPitch, kRailTop,
                 kSegmentWidth, kRailHeight, colors.face);
  }
  filledPixels = 0;

  for (int percent = 0; percent <= 100; percent += 5) {
    const int x = kRailLeft + percent * kRailWidth / 100;
    const bool major = percent % 20 == 0;
    const bool hot = percent >= gauge::kRedZone;
    const auto color = hot ? colors.redMinor : colors.minor;
    tft.drawLine(x, 132, x, major ? 139 : 135, color);
    if (major) {
      char label[5];
      std::snprintf(label, sizeof(label), "%d", percent);
      centeredText(tft, label, x, 148, hot ? colors.red : colors.white, kBackground, 1);
    }
  }

  constexpr const char* labels[]{"GPU TEMP", "VRAM", "CPU", "CPU TEMP", "RAM"};
  for (size_t i = 0; i < kHomeCards.size(); ++i) {
    const auto card = kHomeCards[i];
    tft.fillRect(card.x, card.y, card.width, card.height, colors.face);
    tft.drawRect(card.x, card.y, card.width, card.height, colors.trim);
    centeredText(tft, labels[i], card.x + card.width / 2, card.y + card.height / 4,
                 colors.minor, colors.face, 1);
  }
  shownReadouts = {};
  homeValuesDirty = true;
}

void drawReadout(const dashboard::Area& area, const char* text, uint16_t color,
                 uint16_t background, int scale) {
  if (spriteReady) {
    tile.fillRect(0, 0, area.width, area.height, background);
    centeredText(tile, text, area.width / 2, area.height / 2, color, background, 1, scale);
    tile.pushSprite(area.x, area.y, 0, 0, area.width, area.height);
  } else {
    tft.fillRect(area.x, area.y, area.width, area.height, background);
    centeredText(tft, text, area.x + area.width / 2, area.y + area.height / 2,
                 color, background, 1, scale);
  }
}

bool updateReadout(size_t index, const dashboard::Area& area, const char* text,
                   uint16_t color, uint16_t background, int scale) {
  auto& previous = shownReadouts[index];
  if (std::strcmp(previous.data(), text) == 0) return false;
  drawReadout(area, text, color, background, scale);
  std::snprintf(previous.data(), previous.size(), "%s", text);
  return true;
}

void formatMetric(char (&output)[25], std::optional<float> value, const char* unit) {
  if (value) std::snprintf(output, sizeof(output), "%.0f%s", static_cast<double>(*value), unit);
  else std::strcpy(output, "N/A");
}

bool updateHomeReadouts() {
  if (!homeValuesDirty) return false;
  homeValuesDirty = false;
  const auto& sample = readings.latest;
  char gpu[25];
  formatMetric(gpu, sample.gpu, "%");
  bool drawn = updateReadout(0, kGpuValue, gpu, colors.white, kBackground, 5);

  char labels[5][25];
  formatMetric(labels[0], sample.gpuTemp, " C");
  if (sample.vram) {
    std::snprintf(labels[1], sizeof(labels[1]), "%.1f/%.1f GiB",
                  sample.vram->usedMiB / 1024.0, sample.vram->totalMiB / 1024.0);
  } else {
    std::strcpy(labels[1], "N/A");
  }
  formatMetric(labels[2], readings.hasSample ? std::optional<float>(sample.cpu) : std::nullopt, "%");
  formatMetric(labels[3], sample.cpuTemp, " C");
  formatMetric(labels[4], readings.hasSample ? std::optional<float>(sample.ram) : std::nullopt, "%");

  for (size_t i = 0; i < kHomeCards.size(); ++i) {
    const auto card = kHomeCards[i];
    const dashboard::Area value{card.x + 2, card.y + card.height - 26, card.width - 4, 23};
    const int scale = std::strlen(labels[i]) * 12 <= static_cast<size_t>(value.width) ? 2 : 1;
    drawn |= updateReadout(i + 1, value, labels[i], colors.white, colors.face, scale);
  }
  return drawn;
}

void updateStatusPage(uint32_t now) {
  const uint32_t age = readings.hasSample ? (now - readings.lastValidAt) / 1000 : 0;
  if (statusValuesDirty) {
    dashboard::drawStatusValues(tft, colors, readings);
    statusValuesDirty = false;
  }
  if (ageDirty || age != shownAge) {
    dashboard::drawSampleAge(tft, colors, readings.hasSample, age);
    shownAge = age;
    ageDirty = false;
  }
}

#ifdef DASHBOARD_DIAGNOSTICS
void drawDiagnostics(uint32_t now);
#endif

void repaint(uint32_t now, bool sweeping) {
  tft.fillScreen(kBackground);
  dashboard::drawHeader(tft, screen, colors, sweeping && screen == dashboard::Screen::Home);
  if (screen == dashboard::Screen::Calibrate) {
    dashboard::drawCalibrationPage(tft, colors, calibrationCorner, false);
    return;
  }
  dashboard::drawLink(tft, colors, shownStatus);
  dashboard::drawTabs(tft, colors, screen);
  switch (screen) {
    case dashboard::Screen::Home:
      drawHomeFace();
      drawRail(shownPosition);
      updateHomeReadouts();
      dashboard::drawShortcutView(tft, colors, settings, dashboard::shortcuts, screen, dashboard::kHomeAll);
      dashboard::shortcuts.takeDirty(screen);
      if (!settings.touch.valid()) dashboard::drawTouchHint(tft, colors);
      break;
    case dashboard::Screen::Status:
      dashboard::drawStatusPage(tft, colors);
      statusValuesDirty = ageDirty = true;
      updateStatusPage(now);
#ifdef DASHBOARD_DIAGNOSTICS
      drawDiagnostics(now);
#endif
      break;
    case dashboard::Screen::Shortcut:
      dashboard::drawShortcutView(tft, colors, settings, dashboard::shortcuts, screen, dashboard::kShortcutAll);
      dashboard::shortcuts.takeDirty(screen);
      break;
    case dashboard::Screen::Settings:
      dashboard::drawSettingsPage(tft, colors, settings, kStartupEnabled, saveError);
      break;
    case dashboard::Screen::Calibrate:
      break;
  }
}

void applyPower(display_power::Transition transition, uint32_t now) {
  switch (transition) {
    case display_power::Transition::None:
      return;
    case display_power::Transition::Off:
      digitalWrite(display_power::kBacklightPin, LOW);
      dashboard::shortcuts.tick(screen, false, now);
      break;
    case display_power::Transition::On:
      repaint(now, false);
      digitalWrite(display_power::kBacklightPin, HIGH);
      break;
  }
  touch = {};
  shortcutInputReady = false;
}

void loadSettings() {
  canSave = preferences.begin("pcdash", false);
  saveError = !canSave;
  saved = dashboard::encodeSettings(settings);
  if (canSave && preferences.getBytesLength("settings") == sizeof(saved) &&
      preferences.getBytes("settings", &saved, sizeof(saved)) == sizeof(saved)) {
    settings = dashboard::decodeSettings(saved);
  }
  colors = dashboard::makePalette(settings);
}

void queueSave(uint32_t now) {
  settingsChangedAt = now;
  savePending = true;
}

void saveWhenQuiet(uint32_t now) {
  if (!savePending || now - settingsChangedAt < kSaveQuietMs) {
    return;
  }
  savePending = false;
  const auto next = dashboard::encodeSettings(settings);
  if (std::memcmp(&saved, &next, sizeof(saved)) == 0) {
    return;
  }
  const bool wasError = saveError;
  saveError = !canSave || preferences.putBytes("settings", &next, sizeof(next)) != sizeof(next);
  if (!saveError) {
    saved = next;
  }
  if (power.lit() && wasError != saveError && screen == dashboard::Screen::Settings) {
    dashboard::drawSettingsPage(tft, colors, settings, kStartupEnabled, saveError);
  }
}

void enterCalibration(uint32_t now) {
  calibrationReturn = screen;
  calibrationAt = now;
  calibrationCorner = 0;
  screen = dashboard::Screen::Calibrate;
  repaint(now, startup.active());
}

void leaveCalibration(uint32_t now) {
  screen = calibrationReturn;
  repaint(now, startup.active());
}

void captureCorner(dashboard::Position raw, uint32_t now) {
  calibrationSamples[calibrationCorner++] = raw;
  calibrationAt = now;
  if (calibrationCorner < calibrationSamples.size()) {
    dashboard::drawCalibrationPage(tft, colors, calibrationCorner, false);
  } else if (dashboard::calibrate(calibrationSamples, settings.touch)) {
    queueSave(now);
    leaveCalibration(now);
  } else {
    calibrationCorner = 0;
    dashboard::drawCalibrationPage(tft, colors, calibrationCorner, true);
  }
}

void applyAction(dashboard::Action action, uint32_t now) {
  using dashboard::Action;
  using dashboard::Screen;
  switch (action) {
    case Action::Home:
    case Action::Status:
    case Action::Shortcut:
    case Action::Settings: {
      const Screen next = action == Action::Home ? Screen::Home :
                          action == Action::Status ? Screen::Status :
                          action == Action::Shortcut ? Screen::Shortcut : Screen::Settings;
      if (screen != next) {
        screen = next;
        repaint(now, startup.active());
      }
      return;
    }
    case Action::Calibrate:
      enterCalibration(now);
      return;
    case Action::ResetPeaks:
      readings.resetPeaks();
      statusValuesDirty = true;
      return;
    case Action::Startup:
      if (!kStartupEnabled) return;
      break;
    default:
      break;
  }
  if (dashboard::changeSetting(settings, action)) {
    if (action == Action::ResetSettings) screen = Screen::Home;
    colors = dashboard::makePalette(settings);
    queueSave(now);
    repaint(now, startup.active());
  }
}

void pollTouch(uint32_t now) {
  if (power.lit() && screen == dashboard::Screen::Calibrate && now - calibrationAt >= kCalibrationTimeoutMs) {
    leaveCalibration(now);
  }
  if (now - lastTouchAt < kTouchPollMs) {
    return;
  }
  lastTouchAt = now;
  // Raw TFT_eSPI calls perform one bounded SPI scan each; getTouch/calibrateTouch wait.
  const auto pressure = tft.getTouchRawZ();
  uint16_t x = 0, y = 0;
  if (pressure >= 350 && pressure <= 4000) {
    tft.getTouchRaw(&x, &y);
  }
  const auto event = touch.sample({x > 15 && x < 4080 && y > 15 && y < 4080, {x, y}}, now);
  if (!power.lit()) {
    if (event.gesture == dashboard::Gesture::Hold) {
      applyPower(power.manualWake(now), now);
    }
    return;
  }
  if (event.gesture == dashboard::Gesture::None) {
    return;
  }
  if (screen == dashboard::Screen::Calibrate) {
    if (event.gesture == dashboard::Gesture::Hold) leaveCalibration(now);
    else captureCorner(event.raw, now);
    return;
  }
  const auto position = settings.touch.map(event.raw);
  constexpr auto row = dashboard::homeShortcutArea(0);
  const bool inHomeRow = position.y >= row.y && position.y < row.y + row.height;
  if (screen == dashboard::Screen::Home && !inHomeRow && event.gesture == dashboard::Gesture::Hold) {
    enterCalibration(now);
  } else if (settings.touch.valid()) {
    const auto action = dashboard::hitTest(screen, position, event.gesture);
    if (action != dashboard::Action::None) applyAction(action, now);
    else if (screen == dashboard::Screen::Home || screen == dashboard::Screen::Shortcut) {
      dashboard::shortcuts.touch(screen, position, event.gesture, now);
    }
  }
}

#ifdef DASHBOARD_DIAGNOSTICS
uint32_t lastDrawUs = 0;
uint32_t peakDrawUs = 0;
uint32_t drawnFrames = 0;
uint32_t homeWindowAt = 0;
uint32_t lastHomeFps = 0;
uint32_t statusDiagnosticsAt = 0;
bool measuringHome = false;

void drawDiagnostics(uint32_t now) {
  statusDiagnosticsAt = now;
  char memory[77];
  char performance[77];
  constexpr uint32_t kHeapCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  std::snprintf(memory, sizeof(memory), "HEAP %lu   MAX BLOCK %lu   PSRAM %lu B   %s",
                static_cast<unsigned long>(heap_caps_get_free_size(kHeapCaps)),
                static_cast<unsigned long>(heap_caps_get_largest_free_block(kHeapCaps)),
                static_cast<unsigned long>(ESP.getPsramSize()), spriteReady ? "SPRITE" : "DIRECT");
  std::snprintf(performance, sizeof(performance), "DRAW %lu / %lu us LAST / MAX   HOME %lu FPS",
                static_cast<unsigned long>(lastDrawUs), static_cast<unsigned long>(peakDrawUs),
                static_cast<unsigned long>(lastHomeFps));
  tft.fillRect(0, 238, tft.width(), dashboard::kNavTop - 238, kBackground);
  centeredText(tft, memory, tft.width() / 2, 247, colors.minor, kBackground, 1);
  centeredText(tft, performance, tft.width() / 2, 263, colors.minor, kBackground, 1);
}

void updateDiagnostics(uint32_t now, uint32_t startedUs, bool drawn) {
  if (screen == dashboard::Screen::Home) {
    if (!measuringHome) {
      measuringHome = true;
      homeWindowAt = now;
      drawnFrames = 0;
    }
    if (drawn) {
      lastDrawUs = micros() - startedUs;
      if (lastDrawUs > peakDrawUs) peakDrawUs = lastDrawUs;
      ++drawnFrames;
    }
    if (now - homeWindowAt >= 1000) {
      lastHomeFps = drawnFrames * 1000 / (now - homeWindowAt);
      drawnFrames = 0;
      homeWindowAt = now;
    }
  } else {
    measuringHome = false;
    if (screen == dashboard::Screen::Status && now - statusDiagnosticsAt >= 1000) {
      drawDiagnostics(now);
    }
  }
}
#endif

}  // namespace

void begin() {
  loadSettings();
  pinMode(display_power::kBacklightPin, OUTPUT);
  digitalWrite(display_power::kBacklightPin, HIGH);
  tft.init();
  tft.setRotation(kRotation);

  tile.setAttribute(PSRAM_ENABLE, 0);
  tile.setColorDepth(16);
  spriteReady = tile.createSprite(kGpuValue.width, kGpuValue.height) != nullptr;

  power.begin(millis());
  const bool playIntro = kStartupEnabled && settings.startup && esp_reset_reason() == ESP_RST_POWERON;
  repaint(millis(), playIntro);
  if (playIntro) {
    startup.start(millis());
  }
}

void updateUsage(const UsageSample& sample, uint32_t now) {
  power.received(now);
  if (!readings.hasSample) ageDirty = true;
  statusValuesDirty |= !readings.hasSample || readings.latest.cpu != sample.cpu ||
                       readings.latest.ram != sample.ram || readings.latest.gpu != sample.gpu;
  readings.accept(sample, now);
  homeValuesDirty = true;
  if (!startup.active()) {
    followTelemetry(now);
  }
}

void updateLinkStatus(LinkStatus status) {
  if (status != shownStatus) {
    if (power.lit() && screen != dashboard::Screen::Calibrate) dashboard::drawLink(tft, colors, status);
    shownStatus = status;
  }
}

void tick(uint32_t now) {
  applyPower(power.tick(now, settings.power), now);
  if (!power.lit()) {
    pollTouch(now);
    saveWhenQuiet(now);
    return;
  }
  auto& shortcuts = dashboard::shortcuts;
  shortcuts.tick(screen, shownStatus == LinkStatus::Connected, now);
  const bool shortcutScreen = screen == dashboard::Screen::Home || screen == dashboard::Screen::Shortcut;
  const bool ready = shortcutScreen && shortcuts.online() && shortcuts.loaded(screen);
  if (shortcutScreen && ready != shortcutInputReady) touch = {};
  shortcutInputReady = ready;
  pollTouch(now);
  if (screen == dashboard::Screen::Home || screen == dashboard::Screen::Shortcut) {
    const auto dirty = shortcuts.takeDirty(screen);
    if (dirty) dashboard::drawShortcutView(tft, colors, settings, shortcuts, screen, dirty);
  }
  saveWhenQuiet(now);
  const uint32_t startedUs = micros();
  if (!framePacer.ready(startedUs)) {
    return;
  }
  const bool sweeping = startup.active();
  const float position = sweeping ? startup.advance(now) : gpuMotion.advance(now);
  shownPosition = position;
  bool homeDrawn = false;
  if (screen == dashboard::Screen::Home) {
    homeDrawn = drawRail(position);
    homeDrawn |= updateHomeReadouts();
  } else if (screen == dashboard::Screen::Status) {
    updateStatusPage(now);
  }
#ifdef DASHBOARD_DIAGNOSTICS
  updateDiagnostics(now, startedUs, homeDrawn);
#else
  (void)homeDrawn;
#endif
  if (sweeping && !startup.active()) {
    followTelemetry(now);
    if (screen == dashboard::Screen::Home) dashboard::drawHeader(tft, screen, colors, false);
  }
}

}  // namespace gauge_display
