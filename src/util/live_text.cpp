#include "util/live_text.hpp"

#include <mutex>
#include <unordered_map>
#include <utility>

namespace lazycode::util::live_text {
namespace {

struct Store {
  std::mutex mutex;
  std::unordered_map<std::string, std::string> live;
};

Store &store() {
  static Store value;
  return value;
}

template <class Variant>
Variant overlayVariant(const Variant &message) {
  using schema::session_message::Assistant;
  using schema::session_message::AssistantText;

  const auto *assistant = std::get_if<Assistant>(&message);
  if (assistant == nullptr) return message;

  std::optional<std::string> text;
  {
    auto &s = store();
    std::lock_guard<std::mutex> lock(s.mutex);
    const auto found = s.live.find(assistant->base.id);
    if (found == s.live.end()) return message;
    text = found->second;
  }

  size_t last = assistant->content.size();
  for (size_t i = assistant->content.size(); i > 0; --i) {
    if (std::holds_alternative<AssistantText>(assistant->content[i - 1])) {
      last = i - 1;
      break;
    }
  }
  if (last == assistant->content.size()) return message;

  Variant out = message;
  auto &copied = std::get<Assistant>(out);
  std::get<AssistantText>(copied.content[last]).text = *text;
  return out;
}

}  // namespace

void set(const std::string &messageID, const std::string &text) {
  auto &s = store();
  std::lock_guard<std::mutex> lock(s.mutex);
  s.live[messageID] = text;
}

void append(const std::string &messageID, const std::string &delta) {
  auto &s = store();
  std::lock_guard<std::mutex> lock(s.mutex);
  const auto found = s.live.find(messageID);
  if (found == s.live.end()) return;
  found->second += delta;
}

void clear(const std::string &messageID) {
  auto &s = store();
  std::lock_guard<std::mutex> lock(s.mutex);
  s.live.erase(messageID);
}

schema::session_message::Info overlay(const schema::session_message::Info &message) {
  return overlayVariant(message);
}

schema::session_message::MediaInfo overlay(const schema::session_message::MediaInfo &message) {
  return overlayVariant(message);
}

}  // namespace lazycode::util::live_text
