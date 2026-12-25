#include "util/live_tool_metadata.hpp"

#include <map>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace lazycode::util::live_tool_metadata {
namespace {

using schema::session_message::Assistant;
using schema::session_message::AssistantTool;
using schema::session_message::Metadata;
using schema::session_message::ToolStateRunning;

struct Store {
  std::mutex mutex;
  std::unordered_map<std::string, std::map<std::string, Metadata>> live;
};

Store &store() {
  static Store value;
  return value;
}

AssistantTool overlayPart(const AssistantTool &part, const std::map<std::string, Metadata> &calls) {
  const auto *running = std::get_if<ToolStateRunning>(&part.state);
  if (running == nullptr) return part;
  const auto found = calls.find(part.id);
  if (found == calls.end()) return part;
  AssistantTool out = part;
  auto updated = *running;
  for (const auto &[key, value] : found->second) updated.metadata[key] = value;
  out.state = std::move(updated);
  return out;
}

template <class Variant>
Variant overlayVariant(const Variant &message) {
  const auto *assistant = std::get_if<Assistant>(&message);
  if (assistant == nullptr) return message;

  std::map<std::string, Metadata> calls;
  bool found = false;
  {
    auto &s = store();
    std::lock_guard<std::mutex> lock(s.mutex);
    const auto it = s.live.find(assistant->base.id);
    if (it != s.live.end()) {
      calls = it->second;
      found = true;
    }
  }
  if (!found) return message;

  Variant out = message;
  auto &copied = std::get<Assistant>(out);
  for (auto &part : copied.content) {
    if (auto *tool = std::get_if<AssistantTool>(&part)) *tool = overlayPart(*tool, calls);
  }
  return out;
}

}  // namespace

void set(const std::string &messageID, const std::string &callID, const Metadata &metadata) {
  auto &s = store();
  std::lock_guard<std::mutex> lock(s.mutex);
  s.live[messageID][callID] = metadata;
}

void clear(const std::string &messageID, std::optional<std::string> callID) {
  auto &s = store();
  std::lock_guard<std::mutex> lock(s.mutex);
  if (!callID) {
    s.live.erase(messageID);
    return;
  }
  const auto found = s.live.find(messageID);
  if (found == s.live.end()) return;
  found->second.erase(*callID);
  if (found->second.empty()) s.live.erase(found);
}

schema::session_message::Info overlay(const schema::session_message::Info &message) {
  return overlayVariant(message);
}

schema::session_message::MediaInfo overlay(const schema::session_message::MediaInfo &message) {
  return overlayVariant(message);
}

}  // namespace lazycode::util::live_tool_metadata
