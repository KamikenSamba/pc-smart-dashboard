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

enum class DrawKind { Screen, Outline, Fill, Text };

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

class TFT_eSPI {
 public:
  void init() {}
  void setRotation(int rotation) { assert(rotation == 1); }
  void setTextColor(uint16_t color) { assert(color == TFT_WHITE); }
  void setTextDatum(int datum) { assert(datum == MC_DATUM); }
  void setTextSize(int scale) { assert(scale == 2); }
  int width() const { return 480; }
  int height() const { return 320; }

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
    assert(font == 2);
    drawCalls.push_back({DrawKind::Text, x, y, 0, 0, TFT_WHITE, text});
  }
  void drawString(const String& text, int x, int y, int font) {
    drawString(text.c_str(), x, y, font);
  }
};
