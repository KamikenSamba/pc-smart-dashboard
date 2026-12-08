#include "gauge_display.h"

#include <Arduino.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <esp_system.h>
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
constexpr int kCenterY = 129;
constexpr int kOuterRadius = 90;
constexpr int kReadoutTop = 171;
constexpr int kReadoutWidth = 80;
constexpr int kReadoutHeight = 28;
static_assert(kCenterY - kOuterRadius > 35);
static_assert(kCenterY + kOuterRadius < dashboard::homeShortcutArea(0).y);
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

struct Meter {
  const char* label;
  uint16_t accent;
  int centerX = 0;
  gauge::NeedleMotion motion{};
  gauge::Needle previous{};
  float needlePosition = 0;
  float sampledUsage = 0;
  int shownValue = -1;
};

TFT_eSPI tft;
TFT_eSprite tile(&tft);
bool spriteReady = false;
Meter cpu{"CPU", 0};
Meter ram{"RAM", 0};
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

void drawFace(const Meter& meter) {
  const int x = meter.centerX;
  tft.fillCircle(x, kCenterY, kOuterRadius, colors.face);
  tft.drawCircle(x, kCenterY, kOuterRadius, colors.rim);
  tft.drawCircle(x, kCenterY, kOuterRadius - 3, colors.trim);
  constexpr int kRedStart = gauge::kArcStart + gauge::kArcSweep * gauge::kRedZone / 100;
  tft.drawArc(x, kCenterY, 85, 83, gauge::kArcStart, kRedStart, meter.accent, colors.face);
  tft.drawArc(x, kCenterY, 85, 83, kRedStart,
              gauge::kArcStart + gauge::kArcSweep, colors.red, colors.face);

  for (int percent = 0; percent <= 100; percent += 2) {
    const bool major = percent % 20 == 0;
    const bool middle = percent % 10 == 0;
    const auto outer = gauge::polarPoint(percent, 81);
    const auto inner = gauge::polarPoint(percent, major ? 75 : (middle ? 77 : 79));
    const bool redZone = percent >= gauge::kRedZone;
    const uint16_t tick = redZone ? (major ? colors.red : colors.redMinor) : (major ? colors.white : colors.minor);
    tft.drawLine(x + inner.x, kCenterY + inner.y, x + outer.x, kCenterY + outer.y, tick);
    if (major) {
      const auto labelPoint = gauge::polarPoint(percent, 69);
      char label[4];
      std::snprintf(label, sizeof(label), "%d", percent);
      // Transparent glyph background keeps the radial tick ends intact.
      centeredText(tft, label, x + labelPoint.x, kCenterY + labelPoint.y, tick, tick, 1);
    }
  }

  tft.drawRect(x - kReadoutWidth / 2 - 1, kReadoutTop - 1,
               kReadoutWidth + 2, kReadoutHeight + 2, colors.trim);
  centeredText(tft, meter.label, x, 208, meter.accent, colors.face, 2);
}

template <typename Surface>
void drawTriangle(Surface& surface, const gauge::Needle& needle, int x, int y, uint16_t color) {
  surface.fillTriangle(x + needle.tip.x, y + needle.tip.y,
                       x + needle.left.x, y + needle.left.y,
                       x + needle.right.x, y + needle.right.y, color);
}

template <typename Surface>
void drawNeedle(Surface& surface, const gauge::Needle& needle, int x, int y, uint16_t accent) {
  drawTriangle(surface, needle, x, y, accent);
  surface.drawLine(x, y, x + needle.tip.x, y + needle.tip.y, colors.white);
  surface.fillCircle(x, y, gauge::kHubRadius, colors.trim);
  surface.drawCircle(x, y, gauge::kHubRadius, accent);
  surface.fillCircle(x, y, 3, colors.white);
}

void clearTile(const gauge::Bounds& area) {
  tile.fillRect(area.left - gauge::kTileLeft, area.top - gauge::kTileTop,
                area.width, area.height, colors.face);
}

void pushNeedlePatch(const Meter& meter, const gauge::Bounds& area) {
  tile.pushSprite(meter.centerX + area.left, kCenterY + area.top,
                  area.left - gauge::kTileLeft, area.top - gauge::kTileTop,
                  area.width, area.height);
}

void moveNeedle(Meter& meter, const gauge::Needle& next) {
  if (spriteReady) {
    // Each patch fits within the plain face, even when the angular jump is large.
    const auto previous = meter.previous.bounds();
    const auto current = next.bounds();
    clearTile(previous);
    clearTile(current);
    drawNeedle(tile, next, -gauge::kTileLeft, -gauge::kTileTop, meter.accent);
    tft.startWrite();
    pushNeedlePatch(meter, previous);
    pushNeedlePatch(meter, current);
    tft.endWrite();
  } else {
    tft.startWrite();
    drawTriangle(tft, meter.previous, meter.centerX, kCenterY, colors.face);
    // Erase the center line as well, including its rounded endpoint.
    tft.drawLine(meter.centerX, kCenterY, meter.centerX + meter.previous.tip.x,
                 kCenterY + meter.previous.tip.y, colors.face);
    drawNeedle(tft, next, meter.centerX, kCenterY, meter.accent);
    tft.endWrite();
  }
  meter.previous = next;
}

void drawValue(Meter& meter, int value) {
  char text[12];
  std::snprintf(text, sizeof(text), "%u%%", static_cast<unsigned>(value));
  const int x = meter.centerX - kReadoutWidth / 2;
  if (spriteReady) {
    tile.fillRect(0, 0, kReadoutWidth, kReadoutHeight, kBackground);
    centeredText(tile, text, kReadoutWidth / 2, kReadoutHeight / 2,
                 colors.white, kBackground, 1, 3);
    tile.pushSprite(x, kReadoutTop, 0, 0, kReadoutWidth, kReadoutHeight);
  } else {
    tft.fillRect(x, kReadoutTop, kReadoutWidth, kReadoutHeight, kBackground);
    centeredText(tft, text, meter.centerX, kReadoutTop + kReadoutHeight / 2,
                 colors.white, kBackground, 1, 3);
  }
  meter.shownValue = value;
}

void followTelemetry(uint32_t now) {
  cpu.motion.setTarget(cpu.sampledUsage, now);
  ram.motion.setTarget(ram.sampledUsage, now);
}

bool updateMeter(Meter& meter, float position) {
  bool redrawn = false;
  if (position != meter.needlePosition) {
    meter.needlePosition = position;
    const auto next = gauge::needleAt(position);
    if (!(next == meter.previous)) {
      moveNeedle(meter, next);
      redrawn = true;
    }
  }
  const int value = static_cast<int>(meter.sampledUsage + 0.5f);
  if (value != meter.shownValue) {
    drawValue(meter, value);
    redrawn = true;
  }
  return redrawn;
}

void drawMeterScreen(Meter& meter) {
  drawFace(meter);
  meter.previous = gauge::needleAt(meter.needlePosition);
  drawNeedle(tft, meter.previous, meter.centerX, kCenterY, meter.accent);
  drawValue(meter, static_cast<int>(meter.sampledUsage + 0.5f));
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
      drawMeterScreen(cpu);
      drawMeterScreen(ram);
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
  cpu.accent = colors.cpu;
  ram.accent = colors.ram;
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
    cpu.accent = colors.cpu;
    ram.accent = colors.ram;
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
  cpu.centerX = tft.width() / 4;
  ram.centerX = tft.width() - cpu.centerX;

  tile.setAttribute(PSRAM_ENABLE, 0);
  tile.setColorDepth(16);
  spriteReady = tile.createSprite(gauge::kTileWidth, gauge::kTileHeight) != nullptr;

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
                       readings.latest.ram != sample.ram;
  readings.accept(sample, now);
  cpu.sampledUsage = sample.cpu;
  ram.sampledUsage = sample.ram;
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
  const float sweepPosition = sweeping ? startup.advance(now) : 0;
  const float cpuPosition = sweeping ? sweepPosition : cpu.motion.advance(now);
  const float ramPosition = sweeping ? sweepPosition : ram.motion.advance(now);
  bool cpuDrawn = false;
  bool ramDrawn = false;
  if (screen == dashboard::Screen::Home) {
    cpuDrawn = updateMeter(cpu, cpuPosition);
    ramDrawn = updateMeter(ram, ramPosition);
  } else {
    cpu.needlePosition = cpuPosition;
    ram.needlePosition = ramPosition;
    if (screen == dashboard::Screen::Status) updateStatusPage(now);
  }
#ifdef DASHBOARD_DIAGNOSTICS
  updateDiagnostics(now, startedUs, cpuDrawn || ramDrawn);
#else
  (void)cpuDrawn;
  (void)ramDrawn;
#endif
  if (sweeping && !startup.active()) {
    followTelemetry(now);
    if (screen == dashboard::Screen::Home) dashboard::drawHeader(tft, screen, colors, false);
  }
}

}  // namespace gauge_display
