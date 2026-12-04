#include "dashboard_pages.h"
#include "display_status.h"

#include <TFT_eSPI.h>
#include <cstdio>

namespace dashboard {
namespace {

uint16_t rgb(int r, int g, int b, int scale) {
  r = r * scale / 100;
  g = g * scale / 100;
  b = b * scale / 100;
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

void text(TFT_eSPI& tft, const char* label, int x, int y, uint16_t color,
          int size = 1, int font = 2, int datum = MC_DATUM, uint16_t background = TFT_BLACK) {
  tft.setTextDatum(datum);
  tft.setTextSize(size);
  tft.setTextColor(color, background);
  tft.drawString(label, x, y, font);
}

void button(TFT_eSPI& tft, const Palette& colors, const Area& bounds, const char* label,
            const char* value, uint16_t border) {
  tft.fillRect(bounds.x, bounds.y, bounds.width, bounds.height, colors.face);
  tft.drawRect(bounds.x, bounds.y, bounds.width, bounds.height, border);
  const int center = bounds.x + bounds.width / 2;
  if (value) {
    text(tft, label, center, bounds.y + 18, colors.minor, 1, 2, MC_DATUM, colors.face);
    text(tft, value, center, bounds.y + 40, colors.white, 1, 2, MC_DATUM, colors.face);
  } else {
    text(tft, label, center, bounds.y + bounds.height / 2, colors.white, 1, 2, MC_DATUM, colors.face);
  }
}

void percent(TFT_eSPI& tft, const Palette& colors, int x, int y, float value, bool show,
             uint16_t color, int scale) {
  char label[12] = "--%";
  if (show) {
    std::snprintf(label, sizeof(label), "%u%%", static_cast<unsigned>(value + 0.5f));
  }
  tft.fillRect(x - 65, y - 20, 130, 40, colors.face);
  text(tft, label, x, y, color, scale, 2, MC_DATUM, colors.face);
}

}  // namespace

Palette makePalette(const Settings& settings) {
  const int scale = displayBrightness(settings);
  const auto color = [scale](int r, int g, int b) { return rgb(r, g, b, scale); };
  Palette p{color(8, 13, 19), color(54, 68, 79), color(28, 39, 50), color(233, 244, 251),
            color(110, 131, 149), color(251, 72, 75), color(183, 59, 67),
            color(46, 172, 255), color(58, 223, 139), color(115, 215, 255)};
  if (settings.theme == Theme::Racing) {
    p.cpu = color(255, 83, 70);
    p.ram = color(255, 177, 61);
    p.title = p.ram;
  } else if (settings.theme == Theme::Classic) {
    p.cpu = color(248, 249, 250);
    p.ram = color(177, 191, 201);
    p.title = p.ram;
  }
  return p;
}

void drawHeader(TFT_eSPI& tft, Screen screen, const Palette& colors, bool sweeping) {
  const char* title = "PC SMART DASHBOARD";
  if (screen == Screen::Status) title = "STATUS";
  if (screen == Screen::Settings) title = "SETTINGS";
  if (screen == Screen::Calibrate) title = "TOUCH CALIBRATION";
  text(tft, title, 18, 17, sweeping ? colors.title : colors.white, 2, 2, ML_DATUM);
  tft.drawFastHLine(18, 35, 444, colors.trim);
  tft.drawFastHLine(18, 35, 46, colors.cpu);
  tft.drawFastHLine(416, 35, 46, colors.ram);
}

void drawLink(TFT_eSPI& tft, const Palette& colors, LinkStatus status) {
  tft.fillRect(326, 4, 146, 26, TFT_BLACK);
  const uint16_t color = status == LinkStatus::Connected ? colors.ram :
                        status == LinkStatus::Waiting ? colors.minor : colors.red;
  text(tft, linkStatusText(status), 399, 17, color);
}

void drawTabs(TFT_eSPI& tft, const Palette& colors, Screen screen) {
  const char* labels[]{"METER", "STATUS", "SETTINGS"};
  for (size_t i = 0; i < kTabs.size(); ++i) {
    button(tft, colors, kTabs[i], labels[i], nullptr,
           i == static_cast<size_t>(screen) ? colors.cpu : colors.trim);
  }
}

void drawStatusPage(TFT_eSPI& tft, const Palette& colors) {
  const uint16_t accents[]{colors.cpu, colors.ram};
  const char* labels[]{"CPU", "RAM"};
  for (int i = 0; i < 2; ++i) {
    const int left = 12 + 234 * i;
    tft.fillRect(left, 50, 222, 140, colors.face);
    tft.drawRect(left, 50, 222, 140, colors.trim);
    text(tft, labels[i], left + 111, 68, accents[i], 1, 2, MC_DATUM, colors.face);
    text(tft, "PEAK", left + 39, 154, colors.minor, 1, 2, MC_DATUM, colors.face);
  }
  text(tft, "LAST VALID SAMPLE", 15, 214, colors.minor, 1, 2, ML_DATUM);
  char version[24];
  std::snprintf(version, sizeof(version), "FIRMWARE %s", kFirmwareVersion);
  text(tft, version, 15, 256, colors.minor, 1, 2, ML_DATUM);
  button(tft, colors, kResetPeaks, "RESET PEAKS", nullptr, colors.rim);
}

void drawStatusValues(TFT_eSPI& tft, const Palette& colors, const Readings& readings) {
  percent(tft, colors, 123, 107, readings.latest.cpu, readings.hasSample, colors.cpu, 2);
  percent(tft, colors, 357, 107, readings.latest.ram, readings.hasSample, colors.ram, 2);
  percent(tft, colors, 153, 154, readings.peak.cpu, readings.hasSample, colors.white, 1);
  percent(tft, colors, 387, 154, readings.peak.ram, readings.hasSample, colors.white, 1);
}

void drawSampleAge(TFT_eSPI& tft, const Palette& colors, bool hasSample, uint32_t seconds) {
  char value[26] = "--";
  if (hasSample) {
    std::snprintf(value, sizeof(value), "%lu s", static_cast<unsigned long>(seconds));
  }
  tft.fillRect(15, 225, 232, 22, TFT_BLACK);
  text(tft, value, 15, 236, colors.white, 1, 2, ML_DATUM);
}

void drawSettingsPage(TFT_eSPI& tft, const Palette& colors, const Settings& s,
                      bool canPlayIntro, bool saveError) {
  constexpr const char* kThemes[]{"Sport", "Racing", "Classic"};
  char level[8];
  std::snprintf(level, sizeof(level), "%u%%", static_cast<unsigned>(s.brightness));
  const char* values[]{kThemes[static_cast<size_t>(s.theme)], level, level, s.night ? "ON" : "OFF",
                       !canPlayIntro ? "DISABLED BY BUILD" : (s.startup ? "ON NEXT BOOT" : "OFF NEXT BOOT"),
                       s.touch.valid() ? "CALIBRATED" : "START", "HOLD TO RESET"};
  constexpr const char* labels[]{"THEME", "LIGHT -", "LIGHT +", "NIGHT MODE",
                                 "STARTUP", "TOUCH CALIBRATION", "FACTORY RESET"};
  for (size_t i = 0; i < kSettingsButtons.size(); ++i) {
    button(tft, colors, kSettingsButtons[i], labels[i], values[i], colors.rim);
  }
  text(tft, saveError ? "SAVE FAILED" : "LIGHT ADJUSTS SCREEN COLORS", 240, 260,
       saveError ? colors.red : colors.minor, 1, 1);
}

void drawCalibrationPage(TFT_eSPI& tft, const Palette& colors, size_t corner, bool retry) {
  tft.fillRect(0, 34, kWidth, kHeight - 34, TFT_BLACK);
  text(tft, retry ? "CALIBRATION FAILED - RETRY" : "TAP THE CROSS AND RELEASE", 240, 145,
       retry ? colors.red : colors.white);
  text(tft, "HOLD TO CANCEL", 240, 176, colors.minor);
  char step[8];
  std::snprintf(step, sizeof(step), "%u / 4", static_cast<unsigned>(corner + 1));
  text(tft, step, 240, 204, colors.cpu);
  const Position point = kCalibrationTargets[corner];
  tft.drawCircle(point.x, point.y, 15, colors.cpu);
  tft.drawLine(point.x - 20, point.y, point.x + 20, point.y, colors.white);
  tft.drawLine(point.x, point.y - 20, point.x, point.y + 20, colors.white);
}

void drawTouchHint(TFT_eSPI& tft, const Palette& colors) {
  text(tft, "HOLD SCREEN TO CALIBRATE TOUCH", 240, 267, colors.minor, 1, 1);
}

}  // namespace dashboard
