#pragma once

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

constexpr uint16_t TFT_BLACK = 0x0000;
constexpr uint16_t TFT_WHITE = 0xFFFF;
constexpr uint16_t TFT_BLUE = 0x001F;
constexpr uint16_t TFT_GREEN = 0x07E0;
constexpr int MC_DATUM = 4;
constexpr int ML_DATUM = 3;
constexpr int PSRAM_ENABLE = 3;
constexpr int OUTPUT = 1;
constexpr int HIGH = 1;

inline void pinMode(int pin, int mode) { assert(pin == 27 && mode == OUTPUT); }
inline void digitalWrite(int pin, int level) { assert(pin == 27 && level == HIGH); }

class String {
 public:
  String() = default;
  String(const char* text) : text_(text) {}
  String(float value, unsigned decimals) {
    assert(decimals == 0);
    // Model Arduino-ESP32's zero-decimal rounding and two-character padding.
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%2d", static_cast<int>(double(value) + 0.5));
    text_ = buffer;
  }
  String operator+(const char* suffix) const {
    String result = *this;
    result.text_ += suffix;
    return result;
  }
  bool operator!=(const String& other) const { return text_ != other.text_; }
  size_t length() const { return text_.length(); }
  const char* c_str() const { return text_.c_str(); }

 private:
  std::string text_;
};

enum class DrawKind { Screen, Outline, Fill, Text, Arc, Triangle, SpritePatch };

struct DrawCall {
  DrawKind kind;
  int x;
  int y;
  int width;
  int height;
  uint16_t color;
  std::string text{};
};

inline std::vector<DrawCall> drawCalls;
inline bool spriteAllocationWorks = true;
inline uint16_t simulatedTouchX = 0, simulatedTouchY = 0, simulatedTouchZ = 0;

class TFT_eSPI {
 public:
  void init() {}
  void setRotation(int rotation) { assert(rotation == 1); }
  void setTextColor(uint16_t color) { assert(color == TFT_WHITE); textColor_ = color; }
  void setTextColor(uint16_t color, uint16_t) { textColor_ = color; }
  void setTextDatum(int datum) { assert(datum == MC_DATUM || datum == ML_DATUM); }
  void setTextSize(int scale) { assert(scale == 1 || scale == 2); }
  int width() const { return 480; }
  int height() const { return 320; }
  void startWrite() {}
  void endWrite() {}
  void drawArc(int x, int y, int, int, int start, int end, uint16_t color, uint16_t) {
    drawCalls.push_back({DrawKind::Arc, x, y, start, end, color});
  }
  void drawLine(int, int, int, int, uint16_t) {}
  void drawFastHLine(int, int, int, uint16_t) {}
  void fillCircle(int, int, int, uint16_t) {}
  void drawCircle(int, int, int, uint16_t) {}
  uint16_t getTouchRawZ() { return simulatedTouchZ; }
  uint8_t getTouchRaw(uint16_t* x, uint16_t* y) {
    *x = simulatedTouchX;
    *y = simulatedTouchY;
    return 1;
  }
  void fillTriangle(int x, int y, int, int, int, int, uint16_t color) {
    drawCalls.push_back({DrawKind::Triangle, x, y, 0, 0, color});
  }

  void fillScreen(uint16_t color) {
    drawCalls.push_back({DrawKind::Screen, 0, 0, width(), height(), color});
  }
  void drawRect(int x, int y, int w, int h, uint16_t color) {
    drawCalls.push_back({DrawKind::Outline, x, y, w, h, color});
  }
  void fillRect(int x, int y, int w, int h, uint16_t color) {
    assert(w > 0 && h > 0);
    drawCalls.push_back({DrawKind::Fill, x, y, w, h, color});
  }
  void drawString(const char* text, int x, int y, int font) {
    assert(font == 1 || font == 2);
    drawCalls.push_back({DrawKind::Text, x, y, 0, 0, textColor_, text});
  }
  void drawString(const String& text, int x, int y, int font) {
    drawString(text.c_str(), x, y, font);
  }

 private:
  uint16_t textColor_ = TFT_WHITE;
};

class TFT_eSprite : public TFT_eSPI {
 public:
  explicit TFT_eSprite(TFT_eSPI*) {}
  void setColorDepth(int depth) { assert(depth == 16); }
  void setAttribute(int attr, int value) { assert(attr == PSRAM_ENABLE && value == 0); }
  void* createSprite(int width, int height) {
    width_ = width;
    height_ = height;
    return spriteAllocationWorks ? this : nullptr;
  }
  void pushSprite(int x, int y, int sx, int sy, int w, int h) {
    assert(spriteAllocationWorks);
    assert(sx >= 0 && sy >= 0 && sx + w <= width_ && sy + h <= height_);
    assert(x >= 0 && y >= 0 && x + w <= 480 && y + h <= 320);
    drawCalls.push_back({DrawKind::SpritePatch, x, y, w, h, 0});
  }

 private:
  int width_ = 0;
  int height_ = 0;
};
