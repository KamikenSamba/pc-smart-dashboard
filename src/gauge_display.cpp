#include "gauge_display.h"

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <cstdio>
#ifdef DASHBOARD_DIAGNOSTICS
#include <esp_heap_caps.h>
#endif

#include "display_status.h"
#include "gauge_motion.h"

namespace gauge_display {
namespace {

constexpr uint16_t rgb(int r, int g, int b) {
  return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

constexpr int kBacklightPin = 27;
constexpr int kRotation = 1;
constexpr int kCenterY = 148;
constexpr int kOuterRadius = 109;
constexpr int kReadoutTop = 202;
constexpr int kReadoutWidth = 86;
constexpr int kReadoutHeight = 33;
constexpr int kStatusTop = 280;
constexpr uint16_t kBackground = TFT_BLACK;
constexpr uint16_t kFace = rgb(8, 13, 19);
constexpr uint16_t kRim = rgb(54, 68, 79);
constexpr uint16_t kTrim = rgb(28, 39, 50);
constexpr uint16_t kWhite = rgb(233, 244, 251);
constexpr uint16_t kStartupTitle = rgb(115, 215, 255);
constexpr uint16_t kMinorTick = rgb(110, 131, 149);
constexpr uint16_t kRed = rgb(251, 72, 75);
constexpr uint16_t kRedMinor = rgb(183, 59, 67);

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
Meter cpu{"CPU", rgb(46, 172, 255)};
Meter ram{"RAM", rgb(58, 223, 139)};
LinkStatus shownStatus = LinkStatus::Waiting;
gauge::FramePacer framePacer;
gauge::StartupSweep startup;

template <typename Surface>
void centeredText(Surface& surface, const char* label, int x, int y,
                  uint16_t color, uint16_t background, int font, int size = 1) {
  surface.setTextDatum(MC_DATUM);
  surface.setTextSize(size);
  surface.setTextColor(color, background);
  surface.drawString(label, x, y, font);
}

void drawTitle(bool sweeping) {
  centeredText(tft, "PC SMART DASHBOARD", tft.width() / 2, 17,
               sweeping ? kStartupTitle : kWhite, kBackground, 2, 2);
}

void drawFace(const Meter& meter) {
  const int x = meter.centerX;
  tft.fillCircle(x, kCenterY, kOuterRadius, kFace);
  tft.drawCircle(x, kCenterY, kOuterRadius, kRim);
  tft.drawCircle(x, kCenterY, kOuterRadius - 3, kTrim);
  constexpr int kRedStart = gauge::kArcStart + gauge::kArcSweep * gauge::kRedZone / 100;
  tft.drawArc(x, kCenterY, 102, 100, gauge::kArcStart, kRedStart, meter.accent, kFace);
  tft.drawArc(x, kCenterY, 102, 100, kRedStart,
              gauge::kArcStart + gauge::kArcSweep, kRed, kFace);

  for (int percent = 0; percent <= 100; percent += 2) {
    const bool major = percent % 20 == 0;
    const bool middle = percent % 10 == 0;
    const auto outer = gauge::polarPoint(percent, 98);
    const auto inner = gauge::polarPoint(percent, major ? 92 : (middle ? 94 : 96));
    const bool redZone = percent >= gauge::kRedZone;
    const uint16_t tick = redZone ? (major ? kRed : kRedMinor) : (major ? kWhite : kMinorTick);
    tft.drawLine(x + inner.x, kCenterY + inner.y, x + outer.x, kCenterY + outer.y, tick);
    if (major) {
      const auto labelPoint = gauge::polarPoint(percent, 86);
      char label[4];
      std::snprintf(label, sizeof(label), "%d", percent);
      // Transparent glyph background keeps the radial tick ends intact.
      centeredText(tft, label, x + labelPoint.x, kCenterY + labelPoint.y, tick, tick, 1);
    }
  }

  tft.drawRect(x - kReadoutWidth / 2 - 1, kReadoutTop - 1,
               kReadoutWidth + 2, kReadoutHeight + 2, kTrim);
  centeredText(tft, meter.label, x, 245, meter.accent, kFace, 2);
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
  surface.drawLine(x, y, x + needle.tip.x, y + needle.tip.y, kWhite);
  surface.fillCircle(x, y, gauge::kHubRadius, kTrim);
  surface.drawCircle(x, y, gauge::kHubRadius, accent);
  surface.fillCircle(x, y, 3, kWhite);
}

void clearTile(const gauge::Bounds& area) {
  tile.fillRect(area.left - gauge::kTileLeft, area.top - gauge::kTileTop,
                area.width, area.height, kFace);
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
    drawTriangle(tft, meter.previous, meter.centerX, kCenterY, kFace);
    // Erase the center line as well, including its rounded endpoint.
    tft.drawLine(meter.centerX, kCenterY, meter.centerX + meter.previous.tip.x,
                 kCenterY + meter.previous.tip.y, kFace);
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
                 kWhite, kBackground, 2, 2);
    tile.pushSprite(x, kReadoutTop, 0, 0, kReadoutWidth, kReadoutHeight);
  } else {
    tft.fillRect(x, kReadoutTop, kReadoutWidth, kReadoutHeight, kBackground);
    centeredText(tft, text, meter.centerX, kReadoutTop + kReadoutHeight / 2,
                 kWhite, kBackground, 2, 2);
  }
  meter.shownValue = value;
}

void drawStatus(LinkStatus status) {
  tft.fillRect(0, kStatusTop + 1, tft.width(), tft.height() - kStatusTop - 1, kBackground);
  centeredText(tft, linkStatusText(status), tft.width() / 2, 300, kWhite, kBackground, 2, 2);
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

#ifdef DASHBOARD_DIAGNOSTICS
uint32_t lastDrawUs = 0;
uint32_t peakDrawUs = 0;
uint32_t drawnFrames = 0;
uint32_t lastDiagnosticsMs = 0;

void updateDiagnostics(uint32_t now) {
  const uint32_t windowMs = now - lastDiagnosticsMs;
  if (windowMs < 1000) {
    return;
  }
  lastDiagnosticsMs = now;
  char memory[77];
  char performance[77];
  constexpr uint32_t kHeapCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  std::snprintf(memory, sizeof(memory), "HEAP %lu   MAX BLOCK %lu   PSRAM %lu B   %s",
                static_cast<unsigned long>(heap_caps_get_free_size(kHeapCaps)),
                static_cast<unsigned long>(heap_caps_get_largest_free_block(kHeapCaps)),
                static_cast<unsigned long>(ESP.getPsramSize()), spriteReady ? "SPRITE" : "DIRECT");
  std::snprintf(performance, sizeof(performance), "DRAW %lu / %lu us LAST / MAX   %lu FPS",
                static_cast<unsigned long>(lastDrawUs), static_cast<unsigned long>(peakDrawUs),
                static_cast<unsigned long>(drawnFrames * 1000 / windowMs));
  drawnFrames = 0;
  tft.fillRect(0, 259, tft.width(), 21, kBackground);
  centeredText(tft, memory, tft.width() / 2, 264, kMinorTick, kBackground, 1);
  centeredText(tft, performance, tft.width() / 2, 274, kMinorTick, kBackground, 1);
}
#endif

}  // namespace

void begin() {
  pinMode(kBacklightPin, OUTPUT);
  digitalWrite(kBacklightPin, HIGH);
  tft.init();
  tft.setRotation(kRotation);
  tft.fillScreen(kBackground);
  cpu.centerX = tft.width() / 4;
  ram.centerX = tft.width() - cpu.centerX;

  drawTitle(kStartupEnabled);
  tft.drawFastHLine(20, 35, tft.width() - 40, kTrim);
  tft.drawFastHLine(20, 35, 48, cpu.accent);
  tft.drawFastHLine(tft.width() - 68, 35, 48, ram.accent);
  tft.drawFastHLine(20, kStatusTop, tft.width() - 40, kTrim);

  tile.setAttribute(PSRAM_ENABLE, 0);
  tile.setColorDepth(16);
  spriteReady = tile.createSprite(gauge::kTileWidth, gauge::kTileHeight) != nullptr;

  drawFace(cpu);
  drawFace(ram);
  cpu.previous = gauge::needleAt(0);
  ram.previous = cpu.previous;
  drawNeedle(tft, cpu.previous, cpu.centerX, kCenterY, cpu.accent);
  drawNeedle(tft, ram.previous, ram.centerX, kCenterY, ram.accent);
  drawValue(cpu, 0);
  drawValue(ram, 0);
  drawStatus(shownStatus);
  if (kStartupEnabled) {
    startup.start(millis());
  }
}

void updateUsage(const UsageSample& sample, uint32_t now) {
  cpu.sampledUsage = sample.cpu;
  ram.sampledUsage = sample.ram;
  if (!startup.active()) {
    followTelemetry(now);
  }
}

void updateLinkStatus(LinkStatus status) {
  if (status != shownStatus) {
    drawStatus(status);
    shownStatus = status;
  }
}

void tick(uint32_t now) {
  const uint32_t startedUs = micros();
  if (!framePacer.ready(startedUs)) {
    return;
  }
  const bool sweeping = startup.active();
  const float sweepPosition = sweeping ? startup.advance(now) : 0;
  const bool cpuDrawn = updateMeter(cpu, sweeping ? sweepPosition : cpu.motion.advance(now));
  const bool ramDrawn = updateMeter(ram, sweeping ? sweepPosition : ram.motion.advance(now));
#ifdef DASHBOARD_DIAGNOSTICS
  if (cpuDrawn || ramDrawn) {
    lastDrawUs = micros() - startedUs;
    if (lastDrawUs > peakDrawUs) {
      peakDrawUs = lastDrawUs;
    }
    ++drawnFrames;
  }
#else
  (void)cpuDrawn;
  (void)ramDrawn;
#endif
  if (sweeping && !startup.active()) {
    followTelemetry(now);
    drawTitle(false);
  }
#ifdef DASHBOARD_DIAGNOSTICS
  updateDiagnostics(now);
#endif
}

}  // namespace gauge_display
