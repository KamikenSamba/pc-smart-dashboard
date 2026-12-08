#include "dashboard_pages.h"
#include "display_status.h"
#include "shortcut_deck.h"

#include <cstring>

#include <TFT_eSPI.h>
#include <cstdio>

namespace dashboard {
namespace {

constexpr Area kHeaderLink{326, 4, 146, 26};
constexpr int kHeaderDividerY = 35;
constexpr int kTitleX = 18;
constexpr int kTitleCenterY = 17;
constexpr int kTitleFont = 2;
constexpr int kTitleSize = 2;
constexpr int kTitleRightPadding = 8;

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
    text(tft, label, center, bounds.y + bounds.height / 3, colors.minor, 1, 2, MC_DATUM, colors.face);
    text(tft, value, center, bounds.y + bounds.height * 3 / 4, colors.white, 1, 2, MC_DATUM, colors.face);
  } else {
    text(tft, label, center, bounds.y + bounds.height / 2, colors.white, 1, 2, MC_DATUM, colors.face);
  }
}

void drawShortcutIcon(TFT_eSPI& tft, uint8_t icon, int x, int y, uint16_t color) {
  const auto line = [&](int x0, int y0, int x1, int y1) {
    tft.drawLine(x + x0, y + y0, x + x1, y + y1, color);
  };
  switch (icon) {
    case 0:  // Application window
      tft.drawRect(x - 11, y - 8, 23, 17, color);
      line(-10, -3, 10, -3);
      break;
    case 1:  // Globe
      tft.drawCircle(x, y, 10, color);
      line(-9, 0, 9, 0);
      line(0, -9, 0, 9);
      break;
    case 2:  // Keyboard
      tft.drawRect(x - 12, y - 7, 25, 15, color);
      for (int dot = -8; dot <= 8; dot += 4) line(dot, -2, dot + 1, -2);
      line(-6, 3, 6, 3);
      break;
    case 3:
    case 4:  // Speaker and sound/mute mark
      line(-11, -3, -6, -3);
      line(-11, -3, -11, 3);
      line(-11, 3, -6, 3);
      line(-6, -3, 0, -8);
      line(-6, 3, 0, 8);
      line(0, -8, 0, 8);
      if (icon == 3) {
        line(4, -5, 8, -2);
        line(4, 5, 8, 2);
        line(8, -2, 8, 2);
      } else {
        line(4, -4, 11, 4);
        line(4, 4, 11, -4);
      }
      break;
    case 5:  // Play/pause
      tft.fillTriangle(x - 11, y - 8, x - 11, y + 8, x, y, color);
      tft.fillRect(x + 3, y - 7, 2, 15, color);
      tft.fillRect(x + 8, y - 7, 2, 15, color);
      break;
    case 6:
    case 7: {  // Next/previous
      const int direction = icon == 6 ? 1 : -1;
      tft.fillTriangle(x - 10 * direction, y - 8, x - 10 * direction, y + 8,
                       x + 5 * direction, y, color);
      line(8 * direction, -8, 8 * direction, 8);
      break;
    }
    case 8:  // Padlock
      tft.drawCircle(x, y - 4, 5, color);
      tft.fillRect(x - 8, y - 1, 17, 11, color);
      break;
  }
}

constexpr int statusCardLeft(int index) { return 12 + 154 * index; }

void percent(TFT_eSPI& tft, const Palette& colors, Area area, std::optional<float> value,
             uint16_t color, int scale) {
  char label[12] = "N/A";
  if (value) {
    std::snprintf(label, sizeof(label), "%.0f%%", static_cast<double>(*value));
  }
  tft.fillRect(area.x, area.y, area.width, area.height, colors.face);
  text(tft, label, area.x + area.width / 2, area.y + area.height / 2,
       color, scale, 2, MC_DATUM, colors.face);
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
  const char* title = sweeping ? "PC SMART DASHBOARD" : "GPU LOAD";
  if (screen == Screen::Status) title = "STATUS";
  if (screen == Screen::Shortcut) title = "SHORTCUT";
  if (screen == Screen::Settings) title = "SETTINGS";
  if (screen == Screen::Calibrate) title = "TOUCH CALIBRATION";
  // The startup handoff redraws only this title, leaving the link badge intact.
  tft.fillRect(0, 0, kHeaderLink.x, kHeaderDividerY, TFT_BLACK);
  tft.setTextSize(kTitleSize);
  const int availableWidth = kHeaderLink.x - kTitleX - kTitleRightPadding;
  const int size = tft.textWidth(title, kTitleFont) <= availableWidth ? kTitleSize : 1;
  text(tft, title, kTitleX, kTitleCenterY,
       screen == Screen::Home ? colors.title : colors.white, size, kTitleFont, ML_DATUM);
  if (screen == Screen::Home) return;
  tft.drawFastHLine(18, kHeaderDividerY, 444, colors.trim);
  tft.drawFastHLine(18, kHeaderDividerY, 46, colors.cpu);
  tft.drawFastHLine(416, kHeaderDividerY, 46, colors.ram);
}

void drawLink(TFT_eSPI& tft, const Palette& colors, LinkStatus status) {
  tft.fillRect(kHeaderLink.x, kHeaderLink.y, kHeaderLink.width, kHeaderLink.height, TFT_BLACK);
  const uint16_t color = status == LinkStatus::Connected ? colors.ram :
                        status == LinkStatus::Waiting ? colors.minor : colors.red;
  text(tft, linkStatusText(status), kHeaderLink.x + kHeaderLink.width / 2,
       kHeaderLink.y + kHeaderLink.height / 2, color);
}

void drawTabs(TFT_eSPI& tft, const Palette& colors, Screen screen) {
  const char* labels[]{"HOME", "STATUS", "SHORTCUT", "SETTINGS"};
  for (size_t i = 0; i < kTabs.size(); ++i) {
    button(tft, colors, kTabs[i], labels[i], nullptr,
           i == static_cast<size_t>(screen) ? colors.cpu : colors.trim);
  }
}

void drawStatusPage(TFT_eSPI& tft, const Palette& colors) {
  const uint16_t accents[]{colors.title, colors.cpu, colors.ram};
  const char* labels[]{"GPU", "CPU", "RAM"};
  for (int i = 0; i < 3; ++i) {
    const int left = statusCardLeft(i);
    tft.fillRect(left, 50, 148, 124, colors.face);
    tft.drawRect(left, 50, 148, 124, colors.trim);
    text(tft, labels[i], left + 74, 68, accents[i], 1, 2, MC_DATUM, colors.face);
    text(tft, "PEAK", left + 36, 148, colors.minor, 1, 2, MC_DATUM, colors.face);
  }
  text(tft, "LAST VALID SAMPLE", 15, 185, colors.minor, 1, 2, ML_DATUM);
  char version[24];
  std::snprintf(version, sizeof(version), "FIRMWARE %s", kFirmwareVersion);
  text(tft, version, 15, 222, colors.minor, 1, 2, ML_DATUM);
  button(tft, colors, kResetPeaks, "RESET PEAKS", nullptr, colors.rim);
}

void drawStatusValues(TFT_eSPI& tft, const Palette& colors, const Readings& readings) {
  const auto available = [&](float value) -> std::optional<float> {
    return readings.hasSample ? std::optional<float>(value) : std::nullopt;
  };
  const std::optional<float> current[]{readings.latest.gpu, available(readings.latest.cpu),
                                      available(readings.latest.ram)};
  const std::optional<float> peaks[]{readings.peak.gpu, available(readings.peak.cpu),
                                    available(readings.peak.ram)};
  const uint16_t accents[]{colors.title, colors.cpu, colors.ram};
  for (int i = 0; i < 3; ++i) {
    const int left = statusCardLeft(i);
    percent(tft, colors, {left + 9, 87, 130, 40}, current[i], accents[i], 2);
    percent(tft, colors, {left + 72, 135, 66, 26}, peaks[i], colors.white, 1);
  }
}

void drawSampleAge(TFT_eSPI& tft, const Palette& colors, bool hasSample, uint32_t seconds) {
  char value[26] = "--";
  if (hasSample) {
    std::snprintf(value, sizeof(value), "%lu s", static_cast<unsigned long>(seconds));
  }
  tft.fillRect(15, 193, 232, 22, TFT_BLACK);
  text(tft, value, 15, 204, colors.white, 1, 2, ML_DATUM);
}

void drawSettingsPage(TFT_eSPI& tft, const Palette& colors, const Settings& s,
                      bool canPlayIntro, bool saveError) {
  constexpr const char* kThemes[]{"Sport", "Racing", "Classic"};
  char level[8];
  std::snprintf(level, sizeof(level), "%u%%", static_cast<unsigned>(s.brightness));
  char timeout[12];
  std::snprintf(timeout, sizeof(timeout), "%u s", unsigned(s.power.seconds()));
  const char* values[]{kThemes[static_cast<size_t>(s.theme)], level, level, s.night ? "ON" : "OFF",
                       !canPlayIntro ? "DISABLED BY BUILD" : (s.startup ? "ON NEXT BOOT" : "OFF NEXT BOOT"),
                       s.touch.valid() ? "CALIBRATED" : "START", "HOLD TO RESET",
                       s.power.autoOff ? "ON" : "OFF", s.power.autoWake ? "ON" : "OFF", timeout};
  constexpr const char* labels[]{"THEME", "LIGHT -", "LIGHT +", "NIGHT MODE",
                                 "STARTUP", "TOUCH CALIBRATION", "FACTORY RESET",
                                 "AUTO POWER OFF", "AUTO WAKE", "IDLE TIMEOUT"};
  for (size_t i = 0; i < kSettingsButtons.size(); ++i) {
    button(tft, colors, kSettingsButtons[i], labels[i], values[i], colors.rim);
  }
  text(tft, saveError ? "SAVE FAILED" : "LIGHT ADJUSTS SCREEN COLORS", 240, 269,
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

void drawShortcutView(TFT_eSPI& tft, const Palette& colors, const Settings& settings,
                      const ShortcutDeck& deck, Screen screen, uint16_t dirty) {
  constexpr const char* statuses[]{"", "RUNNING", "OK", "FAILED", "HOLD TO RUN", "BUSY", "NO REPLY"};
  const bool home = screen == Screen::Home;
  const bool ready = deck.online() && deck.loaded(screen);
  const auto feedback = deck.feedback(screen);
  const auto count = home ? kHomeSlots : kShortcutSlots;
  for (size_t slot = 0; slot < count; ++slot) {
    if (!(dirty & (1u << slot))) continue;
    const auto bounds = home ? homeShortcutArea(slot) : shortcutArea(slot);
    const auto& shortcut = deck.button(screen, slot);
    const bool available = ready && shortcut.id[0];
    const bool enabled = available && (!home || settings.touch.valid());
    const bool active = enabled && static_cast<int>(slot) == deck.activeSlot(screen);
    const auto color = shortcut.color;
    const uint16_t accent = enabled
        ? rgb((color >> 16) & 0xff, (color >> 8) & 0xff, color & 0xff, displayBrightness(settings))
        : colors.trim;
    const auto face = active ? colors.rim : colors.face;
    const auto border = active ? (feedback == ShortcutFeedback::Failed ? colors.red : colors.white) : accent;
    tft.fillRect(bounds.x, bounds.y, bounds.width, bounds.height, face);
    tft.drawRect(bounds.x, bounds.y, bounds.width, bounds.height, border);
    const int center = bounds.x + bounds.width / 2;
    if (available) drawShortcutIcon(tft, shortcut.icon, center, bounds.y + (home ? 13 : 19), accent);
    const char* label = available ? shortcut.label : "-";
    if (home && active && feedback != ShortcutFeedback::None) {
      label = statuses[static_cast<size_t>(feedback)];
    }
    const int font = std::strlen(label) > 10 ? 1 : 2;
    text(tft, label, center, bounds.y + (home ? 34 : 41), enabled ? colors.white : colors.minor,
         1, font, MC_DATUM, face);
  }
  if (home || !(dirty & kShortcutFooter)) return;
  tft.fillRect(8, 231, 464, 39, TFT_BLACK);
  button(tft, colors, kPreviousPage, "<", nullptr, deck.online() && deck.page() > 0 ? colors.cpu : colors.trim);
  button(tft, colors, kNextPage, ">", nullptr,
         deck.online() && deck.page() + 1 < deck.pages() ? colors.cpu : colors.trim);
  char footer[40];
  const char* status = statuses[static_cast<size_t>(feedback)];
  if (!deck.online()) {
    std::snprintf(footer, sizeof(footer), "SHORTCUTS OFFLINE");
  } else if (!deck.loaded()) {
    std::snprintf(footer, sizeof(footer), "LOADING PAGE");
  } else if (*deck.pageName()) {
    std::snprintf(footer, sizeof(footer), "%u / %u  %s", unsigned(deck.page() + 1),
                  unsigned(deck.pages()), deck.pageName());
    text(tft, footer, 240, *status ? 242 : 249, colors.white);
    if (*status) text(tft, status, 240, 260, colors.minor, 1, 1);
    return;
  } else {
    std::snprintf(footer, sizeof(footer), "%u / %u  %s", unsigned(deck.page() + 1),
                  unsigned(deck.pages()), status);
  }
  text(tft, footer, 240, 249, ready ? colors.white : colors.minor);
}

void drawTouchHint(TFT_eSPI& tft, const Palette& colors) {
  text(tft, "HOLD SCREEN TO CALIBRATE TOUCH", 240, 220, colors.minor, 1, 1);
}

}  // namespace dashboard
