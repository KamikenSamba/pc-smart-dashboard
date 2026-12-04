#include "dashboard_display.h"

#include <TFT_eSPI.h>

namespace dashboard_display {
namespace {

constexpr int kBacklightPin = 27;
constexpr int kRotation = 1;
constexpr uint16_t kBackgroundColor = TFT_BLACK;
constexpr uint16_t kTextColor = TFT_WHITE;
constexpr int kFont = 2;
constexpr int kTextScale = 2;

constexpr char kTitle[] = "PC SMART DASHBOARD";
constexpr int kTitleY = 20;
constexpr int kCpuPanelLeft = 20;
constexpr int kRamPanelInset = 10;
constexpr int kPanelWidth = 210;
constexpr int kPanelHeight = 180;
constexpr int kPanelLabelY = 110;
constexpr int kValueY = 150;
constexpr int kValueEraseY = 135;
constexpr int kValueEraseWidth = 120;
constexpr int kValueEraseHeight = 32;

constexpr int kBarY = 210;
constexpr int kBarWidth = 170;
constexpr int kBarHeight = 12;
constexpr int kBarBorder = 1;
constexpr int kBarInset = (kPanelWidth - kBarWidth) / 2;
constexpr int kBarInnerWidth = kBarWidth - 2 * kBarBorder;
constexpr int kBarInnerHeight = kBarHeight - 2 * kBarBorder;

constexpr int kStatusTop = 280;
constexpr int kStatusHeight = 40;
constexpr int kStatusY = kStatusTop + kStatusHeight / 2;
constexpr float kInitialUsage = 0;
constexpr float kFullUsage = 100;

struct UsagePanel {
  const char* label;
  uint16_t color;
  int valueEraseInset;
  int left = 0;
  String shownValue{};
  int filledPixels = 0;
};

TFT_eSPI tft;
// Retain the existing text erase area for each panel.
UsagePanel cpuPanel{"CPU", TFT_BLUE, 45};
UsagePanel ramPanel{"RAM", TFT_GREEN, 25};
LinkStatus shownStatus = LinkStatus::Waiting;

void drawPanelBackground(UsagePanel& panel, int left, int top) {
  panel.left = left;
  panel.shownValue = "";
  panel.filledPixels = 0;
  tft.drawRect(left, top, kPanelWidth, kPanelHeight, panel.color);
  tft.drawString(panel.label, left + kPanelWidth / 2, kPanelLabelY, kFont);
  tft.drawRect(left + kBarInset, kBarY, kBarWidth, kBarHeight, panel.color);
}

void updatePanel(UsagePanel& panel, float usage) {
  const String value = String(usage, 0) + "%";
  if (value != panel.shownValue) {
    if (panel.shownValue.length() > 0) {
      tft.fillRect(panel.left + panel.valueEraseInset, kValueEraseY,
                   kValueEraseWidth, kValueEraseHeight, kBackgroundColor);
    }
    tft.drawString(value, panel.left + kPanelWidth / 2, kValueY, kFont);
    panel.shownValue = value;
  }

  const int width = static_cast<int>(kBarInnerWidth * usage / kFullUsage);
  const int innerLeft = panel.left + kBarInset + kBarBorder;
  const int innerTop = kBarY + kBarBorder;
  if (width > panel.filledPixels) {
    tft.fillRect(innerLeft + panel.filledPixels, innerTop,
                 width - panel.filledPixels, kBarInnerHeight, panel.color);
  } else if (width < panel.filledPixels) {
    tft.fillRect(innerLeft + width, innerTop,
                 panel.filledPixels - width, kBarInnerHeight, kBackgroundColor);
  }
  panel.filledPixels = width;
}

void drawLinkStatus(LinkStatus status) {
  const char* label = "WAITING FOR DATA";
  switch (status) {
    case LinkStatus::Waiting:
      break;
    case LinkStatus::Connected:
      label = "CONNECTED";
      break;
    case LinkStatus::DataError:
      label = "DATA ERROR";
      break;
    case LinkStatus::NoSignal:
      label = "NO SIGNAL";
      break;
  }
  tft.fillRect(0, kStatusTop, tft.width(), kStatusHeight, kBackgroundColor);
  tft.drawString(label, tft.width() / 2, kStatusY, kFont);
}

}  // namespace

void begin() {
  pinMode(kBacklightPin, OUTPUT);
  digitalWrite(kBacklightPin, HIGH);

  tft.init();
  tft.setRotation(kRotation);
  tft.fillScreen(kBackgroundColor);
  tft.setTextColor(kTextColor);
  tft.setTextDatum(MC_DATUM);
  tft.setTextSize(kTextScale);

  const int panelTop = (tft.height() - kPanelHeight) / 2;
  tft.drawString(kTitle, tft.width() / 2, kTitleY, kFont);
  drawPanelBackground(cpuPanel, kCpuPanelLeft, panelTop);
  drawPanelBackground(ramPanel, tft.width() / 2 + kRamPanelInset, panelTop);

  updateUsage({kInitialUsage, kInitialUsage});
  shownStatus = LinkStatus::Waiting;
  drawLinkStatus(shownStatus);
}

void updateUsage(const UsageSample& sample) {
  updatePanel(cpuPanel, sample.cpu);
  updatePanel(ramPanel, sample.ram);
}

void updateLinkStatus(LinkStatus status) {
  if (status != shownStatus) {
    drawLinkStatus(status);
    shownStatus = status;
  }
}

}  // namespace dashboard_display
