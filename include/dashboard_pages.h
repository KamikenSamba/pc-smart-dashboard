#pragma once

#include "dashboard_model.h"

class TFT_eSPI;

namespace dashboard {

class ShortcutDeck;

struct Palette {
  uint16_t face, rim, trim, white, minor, red, redMinor, cpu, ram, title;
};

Palette makePalette(const Settings& settings);
void drawHeader(TFT_eSPI& tft, Screen screen, const Palette& colors, bool sweeping);
void drawLink(TFT_eSPI& tft, const Palette& colors, LinkStatus status);
void drawTabs(TFT_eSPI& tft, const Palette& colors, Screen screen);
void drawStatusPage(TFT_eSPI& tft, const Palette& colors);
void drawStatusValues(TFT_eSPI& tft, const Palette& colors, const Readings& readings);
void drawSampleAge(TFT_eSPI& tft, const Palette& colors, bool hasSample, uint32_t seconds);
void drawSettingsPage(TFT_eSPI& tft, const Palette& colors, const Settings& settings,
                      bool canPlayIntro, bool saveError);
void drawCalibrationPage(TFT_eSPI& tft, const Palette& colors, size_t corner, bool retry);
void drawShortcutView(TFT_eSPI& tft, const Palette& colors, const Settings& settings,
                      const ShortcutDeck& deck, Screen screen, uint16_t dirty);
void drawTouchHint(TFT_eSPI& tft, const Palette& colors);

}  // namespace dashboard
