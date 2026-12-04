#pragma once

#include "dashboard_model.h"

namespace dashboard {

constexpr size_t kShortcutSlots = 12;
constexpr uint16_t kShortcutFooter = 1 << kShortcutSlots;
constexpr uint16_t kShortcutAll = (kShortcutFooter << 1) - 1;
constexpr Area kPreviousPage{8, 231, 80, 39};
constexpr Area kNextPage{392, 231, 80, 39};

constexpr Area shortcutArea(size_t slot) {
  return {8 + static_cast<int>(slot % 4) * 117, 43 + static_cast<int>(slot / 4) * 62, 113, 57};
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
  void tick(bool visible, bool connected, uint32_t now);
  void touch(Position position, Gesture gesture, uint32_t now);
  uint16_t takeDirty() { const auto dirty = dirty_; dirty_ = 0; return dirty; }

  bool online() const { return online_; }
  bool loaded() const { return loaded_; }
  uint8_t page() const { return page_; }
  uint8_t pages() const { return pages_; }
  const ShortcutButton& button(size_t slot) const { return buttons_[slot]; }
  ShortcutFeedback feedback() const { return feedback_; }
  int activeSlot() const { return activeSlot_; }

 private:
  void clearPage();
  void setFeedback(int slot, ShortcutFeedback feedback, uint32_t now);
  void press(size_t slot, Gesture gesture, uint32_t now);

  std::array<ShortcutButton, kShortcutSlots> buttons_{};
  char session_[17]{};
  char request_[17]{};
  uint32_t lastOfferAt_ = 0;
  uint32_t lastHelloAt_ = 0;
  bool helloSent_ = false;
  uint32_t lastPageRequest_ = 0;
  uint32_t feedbackAt_ = 0;
  uint16_t seenSlots_ = 0;
  uint16_t dirty_ = 0;
  uint8_t pages_ = 0;
  uint8_t page_ = 0;
  bool online_ = false;
  bool loading_ = false;
  bool loaded_ = false;
  int activeSlot_ = -1;
  ShortcutFeedback feedback_ = ShortcutFeedback::None;
};

extern ShortcutDeck shortcuts;
void receiveShortcutFrame(JsonObjectConst frame, uint32_t now);

}  // namespace dashboard
