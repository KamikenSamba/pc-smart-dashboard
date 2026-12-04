#include "dashboard_display.h"

#include <TFT_eSPI.h>

#include <algorithm>
#include <cassert>
#include <cstdio>

namespace {

void expectRectangle(DrawKind kind, int x, int y, int width, int height, uint16_t color) {
  assert(std::any_of(drawCalls.begin(), drawCalls.end(), [&](const DrawCall& call) {
    return call.kind == kind && call.x == x && call.y == y && call.width == width &&
           call.height == height && call.color == color;
  }));
}

void expectText(const char* text, int x, int y) {
  assert(std::any_of(drawCalls.begin(), drawCalls.end(), [&](const DrawCall& call) {
    return call.kind == DrawKind::Text && call.x == x && call.y == y && call.text == text;
  }));
}

void preservesTheInitialLayout() {
  drawCalls.clear();
  dashboard_display::begin();
  assert(drawCalls.size() == 12);
  expectRectangle(DrawKind::Screen, 0, 0, 480, 320, TFT_BLACK);
  expectText("PC SMART DASHBOARD", 240, 20);
  expectRectangle(DrawKind::Outline, 20, 70, 210, 180, TFT_BLUE);
  expectRectangle(DrawKind::Outline, 250, 70, 210, 180, TFT_GREEN);
  expectRectangle(DrawKind::Outline, 40, 210, 170, 12, TFT_BLUE);
  expectRectangle(DrawKind::Outline, 270, 210, 170, 12, TFT_GREEN);
  expectText("CPU", 125, 110);
  expectText("RAM", 355, 110);
  expectText(" 0%", 125, 150);
  expectText(" 0%", 355, 150);
  expectRectangle(DrawKind::Fill, 0, 280, 480, 40, TFT_BLACK);
  expectText("WAITING FOR DATA", 240, 300);
}

void preservesMeterBoundsAndUpdatesOnlyChangedPixels() {
  dashboard_display::begin();
  drawCalls.clear();
  dashboard_display::updateUsage({50, 25});
  assert(drawCalls.size() == 6);
  expectRectangle(DrawKind::Fill, 65, 135, 120, 32, TFT_BLACK);
  expectRectangle(DrawKind::Fill, 275, 135, 120, 32, TFT_BLACK);
  expectText("50%", 125, 150);
  expectText("25%", 355, 150);
  expectRectangle(DrawKind::Fill, 41, 211, 84, 10, TFT_BLUE);
  expectRectangle(DrawKind::Fill, 271, 211, 42, 10, TFT_GREEN);

  drawCalls.clear();
  dashboard_display::updateUsage({50, 25});
  dashboard_display::updateUsage({50.1f, 25.1f});
  assert(drawCalls.empty());

  dashboard_display::updateUsage({25, 100});
  assert(drawCalls.size() == 6);
  expectRectangle(DrawKind::Fill, 83, 211, 42, 10, TFT_BLACK);
  expectRectangle(DrawKind::Fill, 313, 211, 126, 10, TFT_GREEN);
  expectText("100%", 355, 150);

  drawCalls.clear();
  dashboard_display::updateUsage({0, 100});
  assert(drawCalls.size() == 3);
  expectRectangle(DrawKind::Fill, 41, 211, 42, 10, TFT_BLACK);
  expectText(" 0%", 125, 150);
}

void updatesOnlyTextOrBarWhenItsOwnAppearanceChanges() {
  dashboard_display::begin();
  dashboard_display::updateUsage({48.6f, 0});
  drawCalls.clear();
  dashboard_display::updateUsage({49.4f, 0});
  assert(drawCalls.size() == 1);
  expectRectangle(DrawKind::Fill, 122, 211, 1, 10, TFT_BLUE);

  dashboard_display::updateUsage({49.49f, 0});
  drawCalls.clear();
  dashboard_display::updateUsage({49.5f, 0});
  assert(drawCalls.size() == 2);
  expectRectangle(DrawKind::Fill, 65, 135, 120, 32, TFT_BLACK);
  expectText("50%", 125, 150);
}

void redrawsOnlyTheFooterOnLinkChanges() {
  dashboard_display::begin();
  drawCalls.clear();
  dashboard_display::updateLinkStatus(LinkStatus::Waiting);
  assert(drawCalls.empty());

  const struct { LinkStatus status; const char* text; } changes[] = {
      {LinkStatus::Connected, "CONNECTED"},
      {LinkStatus::DataError, "DATA ERROR"},
      {LinkStatus::NoSignal, "NO SIGNAL"},
      {LinkStatus::Connected, "CONNECTED"},
  };
  for (const auto& change : changes) {
    drawCalls.clear();
    dashboard_display::updateLinkStatus(change.status);
    dashboard_display::updateLinkStatus(change.status);
    assert(drawCalls.size() == 2);
    expectRectangle(DrawKind::Fill, 0, 280, 480, 40, TFT_BLACK);
    expectText(change.text, 240, 300);
  }
}

}  // namespace

int main() {
  preservesTheInitialLayout();
  preservesMeterBoundsAndUpdatesOnlyChangedPixels();
  updatesOnlyTextOrBarWhenItsOwnAppearanceChanges();
  redrawsOnlyTheFooterOnLinkChanges();
  std::puts("Dashboard display: 4 test groups passed");
}
