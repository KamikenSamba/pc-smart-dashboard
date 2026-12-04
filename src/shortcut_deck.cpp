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
constexpr uint8_t kMaxPages = 8;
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

void ShortcutDeck::clearPage() {
  buttons_ = {};
  seenSlots_ = 0;
  loading_ = loaded_ = false;
  request_[0] = '\0';
  activeSlot_ = -1;
  feedback_ = ShortcutFeedback::None;
  dirty_ = kShortcutAll;
}

void ShortcutDeck::receive(JsonObjectConst frame, uint32_t now) {
  const auto session = frame["session"].as<JsonString>();
  if (!token(session)) return;
  const auto type = frame["type"].as<JsonString>();
  if (type == "shortcut_offer") {
    if (!frame["pages"].is<uint8_t>()) return;
    const auto pageCount = frame["pages"].as<uint8_t>();
    if (pageCount < 1 || pageCount > kMaxPages) return;
    if (session != session_ || pages_ != pageCount) {
      std::strcpy(session_, session.c_str());
      pages_ = pageCount;
      page_ = 0;
      clearPage();
    }
    lastOfferAt_ = now;
  } else if (session == session_ && online_ && now - lastOfferAt_ < kOfferTimeoutMs) {
    if (type == "shortcut_result") {
      if (feedback_ != ShortcutFeedback::Pending || frame["request"].as<JsonString>() != request_) return;
      const auto status = frame["status"].as<JsonString>();
      if (status == "ok" || status == "error" || status == "busy" || status == "rejected" ||
          status == "duplicate") {
        setFeedback(activeSlot_, status == "ok" ? ShortcutFeedback::Done : ShortcutFeedback::Failed, now);
      }
      return;
    }
    if (!loading_ || !frame["page"].is<uint8_t>() || frame["page"].as<uint8_t>() != page_) return;
    if (type == "shortcut_slot" && frame["slot"].is<uint8_t>()) {
      const auto slot = frame["slot"].as<uint8_t>();
      if (slot < buttons_.size() && readButton(frame, buttons_[slot])) seenSlots_ |= 1u << slot;
    } else if (type == "shortcut_end" && frame["mask"].is<uint16_t>() &&
               frame["mask"].as<uint16_t>() == seenSlots_) {
      loaded_ = true;
      loading_ = false;
      dirty_ = kShortcutAll;
    }
  }
}

void ShortcutDeck::tick(bool visible, bool connected, uint32_t now) {
  const bool online = connected && session_[0] && now - lastOfferAt_ < kOfferTimeoutMs;
  if (online != online_) {
    online_ = online;
    clearPage();
  }
  if (!online_ && visible && connected && (!helloSent_ || now - lastHelloAt_ >= kPageRetryMs)) {
    constexpr char hello[] = "{\"type\":\"shortcut_hello\"}\n";
    if (sendFrame(hello, sizeof(hello) - 1, sizeof(hello))) {
      helloSent_ = true;
      lastHelloAt_ = now;
    }
  }
  if (online_ && visible && !loaded_ && (!loading_ || now - lastPageRequest_ >= kPageRetryMs)) {
    char line[90];
    const int size = std::snprintf(line, sizeof(line),
        "{\"type\":\"shortcut_page\",\"session\":\"%s\",\"page\":%u}\n", session_, unsigned(page_));
    if (sendFrame(line, size, sizeof(line))) {
      loading_ = true;
      lastPageRequest_ = now;
      seenSlots_ = 0;
      buttons_ = {};
    }
  }
  if (feedback_ == ShortcutFeedback::Pending && now - feedbackAt_ >= kResultTimeoutMs) {
    setFeedback(activeSlot_, ShortcutFeedback::NoReply, now);
  } else if (feedback_ != ShortcutFeedback::None && feedback_ != ShortcutFeedback::Pending &&
             now - feedbackAt_ >= kFeedbackMs) {
    setFeedback(-1, ShortcutFeedback::None, now);
  }
}

void ShortcutDeck::setFeedback(int slot, ShortcutFeedback feedback, uint32_t now) {
  if (activeSlot_ >= 0) dirty_ |= 1u << activeSlot_;
  if (slot >= 0) dirty_ |= 1u << slot;
  activeSlot_ = slot;
  feedback_ = feedback;
  feedbackAt_ = now;
  dirty_ |= kShortcutFooter;
}

void ShortcutDeck::touch(Position position, Gesture gesture, uint32_t now) {
  if (!online_ || feedback_ == ShortcutFeedback::Pending) return;
  if (gesture == Gesture::Tap && kPreviousPage.contains(position) && page_ > 0) {
    --page_;
    clearPage();
    return;
  }
  if (gesture == Gesture::Tap && kNextPage.contains(position) && page_ + 1 < pages_) {
    ++page_;
    clearPage();
    return;
  }
  if (!loaded_) return;
  for (size_t slot = 0; slot < buttons_.size(); ++slot) {
    if (buttons_[slot].id[0] && shortcutArea(slot).contains(position)) {
      press(slot, gesture, now);
      return;
    }
  }
}

void ShortcutDeck::press(size_t slot, Gesture gesture, uint32_t now) {
  const auto& button = buttons_[slot];
  if (button.hold && gesture == Gesture::Tap) {
    setFeedback(slot, ShortcutFeedback::Hold, now);
    return;
  }
  if (gesture != (button.hold ? Gesture::Hold : Gesture::Tap)) return;
  const unsigned long upper = esp_random();
  const unsigned long lower = esp_random();
  std::snprintf(request_, sizeof(request_), "%08lx%08lx", upper, lower);
  char line[128];
  const int size = std::snprintf(line, sizeof(line),
      "{\"type\":\"shortcut_press\",\"session\":\"%s\",\"id\":\"%s\",\"request\":\"%s\",\"hold\":%s}\n",
      session_, button.id, request_, button.hold ? "true" : "false");
  const bool sent = sendFrame(line, size, sizeof(line));
  setFeedback(slot, sent ? ShortcutFeedback::Pending : ShortcutFeedback::Busy, now);
}

}  // namespace dashboard
