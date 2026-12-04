#pragma once

#include "dashboard_model.h"

namespace dashboard {

constexpr size_t kShortcutSlots = 12;
constexpr size_t kHomeSlots = 4;
constexpr uint8_t kMaxShortcutPages = 8;
// The first value outside the numbered pages addresses the HOME row.
constexpr uint8_t kHomePage = kMaxShortcutPages;
constexpr uint16_t kShortcutFooter = 1 << kShortcutSlots;
constexpr uint16_t kShortcutAll = (kShortcutFooter << 1) - 1;
constexpr uint16_t kHomeAll = (1 << kHomeSlots) - 1;
constexpr Area kPreviousPage{8, 231, 80, 39};
constexpr Area kNextPage{392, 231, 80, 39};

constexpr Area shortcutArea(size_t slot) {
  return {8 + static_cast<int>(slot % 4) * 117, 43 + static_cast<int>(slot / 4) * 62, 113, 57};
}

constexpr Area homeShortcutArea(size_t slot) {
  return {8 + static_cast<int>(slot) * 117, 225, 113, 47};
}

struct ShortcutButton {
  char id[17]{};
  char label[13]{};
  uint32_t color = 0;
  uint8_t icon = 0;
  bool hold = false;
};

enum class ShortcutFeedback { None, Pending, Done, Failed, Hold, Busy, NoReply };

class ShortcutDeck {
 public:
  void receive(JsonObjectConst frame, uint32_t now);
  void tick(Screen screen, bool connected, uint32_t now);
  void touch(Screen screen, Position position, Gesture gesture, uint32_t now);
  uint16_t takeDirty(Screen screen);

  bool online() const { return online_; }
  bool loaded(Screen screen = Screen::Shortcut) const;
  uint8_t page() const { return page_; }
  uint8_t pages() const { return pages_; }
  const char* pageName() const { return pageName_; }
  const ShortcutButton& button(Screen screen, size_t slot) const;
  ShortcutFeedback feedback(Screen screen = Screen::Shortcut) const;
  int activeSlot(Screen screen) const { return screen == activeScreen_ ? activeSlot_ : -1; }

 private:
  struct Transfer {
    uint32_t requestedAt = 0;
    uint16_t seen = 0;
    bool loading = false;
    bool loaded = false;
  };

  void clearPage();
  void resetLayouts();
  void receiveLayout(JsonObjectConst frame);
  void requestLayout(Screen screen, uint32_t now);
  void setFeedback(Screen screen, int slot, ShortcutFeedback feedback, uint32_t now);
  void press(Screen screen, size_t slot, Gesture gesture, uint32_t now);

  std::array<ShortcutButton, kShortcutSlots> buttons_{};
  std::array<ShortcutButton, kHomeSlots> home_{};
  Transfer pageTransfer_;
  Transfer homeTransfer_;
  char pageName_[17]{};
  char session_[17]{};
  char request_[17]{};
  uint32_t lastOfferAt_ = 0;
  uint32_t lastHelloAt_ = 0;
  bool helloSent_ = false;
  uint32_t feedbackAt_ = 0;
  uint16_t dirty_ = 0;
  uint16_t homeDirty_ = 0;
  uint8_t pages_ = 0;
  uint8_t page_ = 0;
  bool online_ = false;
  bool homeOffered_ = false;
  Screen activeScreen_ = Screen::Shortcut;
  int activeSlot_ = -1;
  ShortcutFeedback feedback_ = ShortcutFeedback::None;
};

extern ShortcutDeck shortcuts;
void receiveShortcutFrame(JsonObjectConst frame, uint32_t now);

}  // namespace dashboard
