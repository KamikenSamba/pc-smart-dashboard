#include "shortcut_deck.h"

#include <Arduino.h>
#include <esp_random.h>

#include <cstdio>
#include <cstring>

namespace dashboard {
namespace {

constexpr uint32_t kOfferTimeoutMs = 3500;
constexpr uint32_t kPageRetryMs = 1000;
constexpr uint32_t kResultTimeoutMs = 2500;
constexpr uint32_t kFeedbackMs = 1200;
constexpr uint8_t kIconCount = 9;

bool validChars(JsonString value, size_t min, size_t max, const char* additional,
                bool letters = true) {
  if (value.isNull() || value.size() < min || value.size() > max) return false;
  for (size_t i = 0; i < value.size(); ++i) {
    const char c = value.c_str()[i];
    if ((c >= '0' && c <= '9') || (letters && c >= 'A' && c <= 'Z') ||
        (letters && c >= 'a' && c <= 'z') || (c != '\0' && std::strchr(additional, c))) {
      continue;
    }
    return false;
  }
  return true;
}

bool token(JsonString value) { return validChars(value, 16, 16, "abcdef", false); }

bool sendFrame(const char* line, int size, size_t capacity) {
  if (size <= 0 || static_cast<size_t>(size) >= capacity || size > Serial.availableForWrite()) {
    return false;
  }
  return Serial.write(reinterpret_cast<const uint8_t*>(line), size) == static_cast<size_t>(size);
}

bool readButton(JsonObjectConst frame, ShortcutButton& result) {
  const auto id = frame["id"].as<JsonString>();
  const auto label = frame["label"].as<JsonString>();
  if (!validChars(id, 1, 16, "_-") || !validChars(label, 1, 12, " ._+&()/!-") ||
      !frame["color"].is<uint32_t>() || frame["color"].as<uint32_t>() > 0xffffff ||
      !frame["icon"].is<uint8_t>() || frame["icon"].as<uint8_t>() >= kIconCount ||
      !frame["hold"].is<bool>()) {
    return false;
  }
  std::strcpy(result.id, id.c_str());
  std::strcpy(result.label, label.c_str());
  result.color = frame["color"].as<uint32_t>();
  result.icon = frame["icon"].as<uint8_t>();
  result.hold = frame["hold"].as<bool>();
  return true;
}

}  // namespace

ShortcutDeck shortcuts;

void receiveShortcutFrame(JsonObjectConst frame, uint32_t now) {
  shortcuts.receive(frame, now);
}

uint16_t ShortcutDeck::takeDirty(Screen screen) {
  auto& dirty = screen == Screen::Home ? homeDirty_ : dirty_;
  const auto result = dirty;
  dirty = 0;
  return result;
}

const ShortcutButton& ShortcutDeck::button(Screen screen, size_t slot) const {
  return screen == Screen::Home ? home_[slot] : buttons_[slot];
}

bool ShortcutDeck::loaded(Screen screen) const {
  return screen == Screen::Home ? homeTransfer_.loaded : pageTransfer_.loaded;
}

ShortcutFeedback ShortcutDeck::feedback(Screen screen) const {
  return screen == activeScreen_ ? feedback_ : ShortcutFeedback::None;
}

void ShortcutDeck::clearPage() {
  buttons_ = {};
  pageName_[0] = '\0';
  pageTransfer_ = {};
  dirty_ = kShortcutAll;
}

void ShortcutDeck::resetLayouts() {
  clearPage();
  home_ = {};
  homeTransfer_ = {};
  homeDirty_ = kHomeAll;
  request_[0] = '\0';
  activeSlot_ = -1;
  feedback_ = ShortcutFeedback::None;
}

void ShortcutDeck::receiveLayout(JsonObjectConst frame) {
  if (!frame["page"].is<uint8_t>()) return;
  const auto page = frame["page"].as<uint8_t>();
  const bool home = page == kHomePage;
  if (home ? !homeOffered_ : page != page_) return;

  auto& transfer = home ? homeTransfer_ : pageTransfer_;
  if (!transfer.loading) return;

  const auto type = frame["type"].as<JsonString>();
  if (type == "shortcut_slot" && frame["slot"].is<uint8_t>()) {
    const auto slot = frame["slot"].as<uint8_t>();
    if (slot < (home ? home_.size() : buttons_.size()) &&
        readButton(frame, home ? home_[slot] : buttons_[slot])) {
      transfer.seen |= 1u << slot;
    }
  } else if (type == "shortcut_end" && frame["mask"].is<uint16_t>() &&
             frame["mask"].as<uint16_t>() == transfer.seen) {
    if (!home) {
      const auto name = frame["name"].as<JsonString>();
      if (!frame["name"].isUnbound() && !validChars(name, 1, 16, " ._+&()/!-")) return;
      if (!name.isNull()) std::strcpy(pageName_, name.c_str());
    }
    transfer.loaded = true;
    transfer.loading = false;
    if (home) homeDirty_ = kHomeAll;
    else dirty_ = kShortcutAll;
  }
}

void ShortcutDeck::receive(JsonObjectConst frame, uint32_t now) {
  const auto session = frame["session"].as<JsonString>();
  if (!token(session)) return;
  const auto type = frame["type"].as<JsonString>();
  if (type == "shortcut_offer") {
    if (!frame["pages"].is<uint8_t>()) return;
    const auto pageCount = frame["pages"].as<uint8_t>();
    if (pageCount < 1 || pageCount > kMaxShortcutPages) return;
    const bool home = frame["home"].is<bool>() && frame["home"].as<bool>();
    if (session != session_ || pages_ != pageCount || home != homeOffered_) {
      std::strcpy(session_, session.c_str());
      pages_ = pageCount;
      page_ = 0;
      homeOffered_ = home;
      resetLayouts();
    }
    lastOfferAt_ = now;
  } else if (session == session_ && online_ && now - lastOfferAt_ < kOfferTimeoutMs) {
    if (type == "shortcut_result") {
      if (feedback_ != ShortcutFeedback::Pending || frame["request"].as<JsonString>() != request_) return;
      const auto status = frame["status"].as<JsonString>();
      if (status == "ok" || status == "error" || status == "busy" || status == "rejected" ||
          status == "duplicate") {
        setFeedback(activeScreen_, activeSlot_,
                    status == "ok" ? ShortcutFeedback::Done : ShortcutFeedback::Failed, now);
      }
    } else {
      receiveLayout(frame);
    }
  }
}

void ShortcutDeck::requestLayout(Screen screen, uint32_t now) {
  const bool home = screen == Screen::Home;
  if (home && !homeOffered_) return;
  auto& transfer = home ? homeTransfer_ : pageTransfer_;
  if (transfer.loaded || (transfer.loading && now - transfer.requestedAt < kPageRetryMs)) return;

  char line[90];
  const int size = std::snprintf(line, sizeof(line),
      "{\"type\":\"shortcut_page\",\"session\":\"%s\",\"page\":%u}\n",
      session_, unsigned(home ? kHomePage : page_));
  if (sendFrame(line, size, sizeof(line))) {
    // The PC sends one layout at a time. A new request supersedes the other
    // layout's unfinished transfer, but a complete layout stays usable.
    auto& other = home ? pageTransfer_ : homeTransfer_;
    other.loading = false;
    transfer = {now, 0, true, false};
    if (home) home_ = {};
    else buttons_ = {};
  }
}

void ShortcutDeck::tick(Screen screen, bool connected, uint32_t now) {
  const bool visible = screen == Screen::Home || screen == Screen::Shortcut;
  const bool online = connected && session_[0] && now - lastOfferAt_ < kOfferTimeoutMs;
  if (online != online_) {
    online_ = online;
    resetLayouts();
  }
  if (!online_ && visible && connected && (!helloSent_ || now - lastHelloAt_ >= kPageRetryMs)) {
    constexpr char hello[] = "{\"type\":\"shortcut_hello\"}\n";
    if (sendFrame(hello, sizeof(hello) - 1, sizeof(hello))) {
      helloSent_ = true;
      lastHelloAt_ = now;
    }
  }
  if (online_ && visible) requestLayout(screen, now);
  if (feedback_ == ShortcutFeedback::Pending && now - feedbackAt_ >= kResultTimeoutMs) {
    setFeedback(activeScreen_, activeSlot_, ShortcutFeedback::NoReply, now);
  } else if (feedback_ != ShortcutFeedback::None && feedback_ != ShortcutFeedback::Pending &&
             now - feedbackAt_ >= kFeedbackMs) {
    setFeedback(activeScreen_, -1, ShortcutFeedback::None, now);
  }
}

void ShortcutDeck::setFeedback(Screen screen, int slot, ShortcutFeedback feedback, uint32_t now) {
  if (activeSlot_ >= 0) {
    auto& previousDirty = activeScreen_ == Screen::Home ? homeDirty_ : dirty_;
    previousDirty |= 1u << activeSlot_;
    if (activeScreen_ == Screen::Shortcut) previousDirty |= kShortcutFooter;
  }
  auto& dirty = screen == Screen::Home ? homeDirty_ : dirty_;
  if (slot >= 0) dirty |= 1u << slot;
  if (screen == Screen::Shortcut) dirty |= kShortcutFooter;
  activeScreen_ = screen;
  activeSlot_ = slot;
  feedback_ = feedback;
  feedbackAt_ = now;
}

void ShortcutDeck::touch(Screen screen, Position position, Gesture gesture, uint32_t now) {
  if (!online_ || feedback_ == ShortcutFeedback::Pending) return;
  const bool home = screen == Screen::Home;
  if (!home && gesture == Gesture::Tap) {
    int next = page_;
    if (kPreviousPage.contains(position) && page_ > 0) --next;
    if (kNextPage.contains(position) && page_ + 1 < pages_) ++next;
    if (next != page_) {
      page_ = next;
      if (activeScreen_ == screen) setFeedback(screen, -1, ShortcutFeedback::None, now);
      clearPage();
      return;
    }
  }
  if (!loaded(screen)) return;

  const auto count = home ? home_.size() : buttons_.size();
  for (size_t slot = 0; slot < count; ++slot) {
    const auto area = home ? homeShortcutArea(slot) : shortcutArea(slot);
    if (button(screen, slot).id[0] && area.contains(position)) {
      press(screen, slot, gesture, now);
      return;
    }
  }
}

void ShortcutDeck::press(Screen screen, size_t slot, Gesture gesture, uint32_t now) {
  const auto& shortcut = button(screen, slot);
  if (shortcut.hold && gesture == Gesture::Tap) {
    setFeedback(screen, slot, ShortcutFeedback::Hold, now);
    return;
  }
  if (gesture != (shortcut.hold ? Gesture::Hold : Gesture::Tap)) return;
  const unsigned long upper = esp_random();
  const unsigned long lower = esp_random();
  std::snprintf(request_, sizeof(request_), "%08lx%08lx", upper, lower);
  char line[128];
  const int size = std::snprintf(line, sizeof(line),
      "{\"type\":\"shortcut_press\",\"session\":\"%s\",\"id\":\"%s\",\"request\":\"%s\",\"hold\":%s}\n",
      session_, shortcut.id, request_, shortcut.hold ? "true" : "false");
  const bool sent = sendFrame(line, size, sizeof(line));
  setFeedback(screen, slot, sent ? ShortcutFeedback::Pending : ShortcutFeedback::Busy, now);
}

}  // namespace dashboard
