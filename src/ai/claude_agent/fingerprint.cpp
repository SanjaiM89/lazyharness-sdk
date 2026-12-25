#include "ai/claude_agent/fingerprint.hpp"

#include <algorithm>
#include <variant>

#include "ai/claude_agent/prompt.hpp"
#include "util/base64.hpp"
#include "util/canonical_json.hpp"
#include "util/hash.hpp"

namespace lazycode::ai::claude_agent::fingerprint {
namespace {

using lazycode::schema::Json;

std::string hashJson(const Json &value) { return lazycode::util::hash::sha256(lazycode::util::canonicalJson(value)); }

// opencode sends thinking and provider options differently depending on the
// target model, so they don't count.
std::vector<Json> visible(const prompt::Message &message) {
  std::vector<Json> parts;
  std::string text;
  auto flush = [&] {
    if (!text.empty()) {
      parts.push_back(Json{{"type", "text"}, {"text", text}});
      text.clear();
    }
  };
  for (const auto &part : message.content) {
    using Type = prompt::Part::Type;
    if (part.type == Type::Reasoning) continue;
    if (part.type == Type::Text) {
      text += part.text;
      continue;
    }
    flush();
    if (part.type == Type::File) {
      std::string data;
      if (part.data.kind == prompt::FileData::Kind::Url || part.data.kind == prompt::FileData::Kind::Base64) {
        data = part.data.value;
      } else {
        data = lazycode::util::bytesToBase64(part.data.raw);
      }
      parts.push_back(Json{{"type", "file"}, {"mediaType", part.mediaType}, {"data", data}});
      continue;
    }
    if (part.type == Type::ToolCall) {
      parts.push_back(Json{{"type", "tool-call"},
                           {"id", part.toolCallId},
                           {"name", part.toolName},
                           {"input", part.input}});
      continue;
    }
    if (part.type == Type::ToolResult) {
      Json output = part.output;
      if (output.is_object()) {
        output.erase("providerOptions");
        if (output.contains("type") && output["type"] == "content" && output.contains("value") &&
            output["value"].is_array()) {
          for (auto &item : output["value"]) {
            if (item.is_object()) item.erase("providerOptions");
          }
        }
      }
      parts.push_back(Json{{"type", "tool-result"},
                           {"id", part.toolCallId},
                           {"name", part.toolName},
                           {"output", output}});
    }
  }
  flush();
  return parts;
}

Json groupFingerprint(const std::string &role, const std::vector<std::string> &members) {
  Json list = Json::array();
  for (const auto &member : members) list.push_back(member);
  return Json{{"role", role}, {"members", list}};
}

}  // namespace

bool isToolMedia(const prompt::Message &message) {
  if (message.role != prompt::Role::User || message.content.size() <= 1) return false;
  if (message.content[0].type != prompt::Part::Type::Text ||
      message.content[0].text != "Attached media from tool result:")
    return false;
  for (std::size_t index = 1; index < message.content.size(); index++) {
    if (message.content[index].type != prompt::Part::Type::File) return false;
  }
  return true;
}

std::vector<Group> groups(const prompt::Prompt &value, const std::vector<CheckpointHash> &prefix) {
  std::vector<Group> result;
  std::size_t i = 0;
  while (i < value.size()) {
    const auto &message = value[i];
    const std::size_t start = i;
    i++;
    if (message.role == prompt::Role::System) continue;
    const auto parts = visible(message);
    if (parts.empty()) continue;
    const std::string role(prompt::roleName(message.role));
    std::vector<std::string> members;
    members.push_back(hashJson(Json(parts)));
    if (message.role == prompt::Role::User) {
      while (i < value.size()) {
        // A submitted input remains a boundary even when a later user message
        // arrives without a visible reply.
        std::vector<std::string> sorted = members;
        std::sort(sorted.begin(), sorted.end());
        if (result.size() < prefix.size() &&
            hashJson(groupFingerprint(role, sorted)) == prefix[result.size()].hash)
          break;
        const auto &next = value[i];
        if (next.role != prompt::Role::User) break;
        members.push_back(hashJson(Json(visible(next))));
        i++;
      }
      std::sort(members.begin(), members.end());
    }
    if (message.role == prompt::Role::Tool) {
      if (i < value.size() && value[i].role == prompt::Role::User && isToolMedia(value[i])) {
        members.push_back(hashJson(Json(visible(value[i]))));
        i++;
      }
    }
    result.push_back(Group{hashJson(groupFingerprint(role, members)), role, start, i});
  }
  return result;
}

}  // namespace lazycode::ai::claude_agent::fingerprint
