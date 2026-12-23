#include "schema/session_legacy.hpp"

#include <string>
#include <utility>
#include <vector>

namespace lazycode::schema::session_legacy {
namespace {

bool isRecord(const Json &value) { return value.is_object(); }

Json omit(const Json &value, const char *key) {
  if (!value.contains(key)) return value;
  Json out = value;
  out.erase(key);
  return out;
}

// The current name wins when a payload carries both.
Json rename(const Json &value, const char *from, const char *to) {
  if (!value.contains(from)) return value;
  Json moved = value.at(from);
  Json out = omit(value, from);
  if (out.contains(to)) return out;
  out[to] = std::move(moved);
  return out;
}

Json mediaPart(const Json &message) {
  if (!isRecord(message) || !message.contains("content") || !message.at("content").is_array()) return message;
  Json out = message;
  Json content = Json::array();
  for (const Json &part : message.at("content")) {
    if (!isRecord(part) || !part.contains("type") || part.at("type") != "media" || part.contains("media") ||
        !part.contains("data") || !part.at("data").is_string()) {
      content.push_back(part);
      continue;
    }
    Json upgraded = omit(omit(part, "mediaType"), "data");
    upgraded["media"] = Json{{"source", {{"type", "base64"}, {"data", part.at("data")}, {"mediaType", part.value("mediaType", Json())}}}};
    content.push_back(std::move(upgraded));
  }
  out["content"] = std::move(content);
  return out;
}

// The window moves to `native.messages`; the `native` stored beside it was
// never replayed.
Json providerContext(const Json &value) {
  if (!value.contains("providerContext") || !isRecord(value.at("providerContext"))) return omit(value, "providerContext");
  const Json &context = value.at("providerContext");
  Json native = Json::object();
  if (context.contains("messages")) {
    const Json &messages = context.at("messages");
    if (messages.is_array()) {
      Json mapped = Json::array();
      for (const Json &entry : messages) mapped.push_back(mediaPart(entry));
      native["messages"] = std::move(mapped);
    } else {
      native["messages"] = messages;
    }
  }
  Json out = omit(value, "providerContext");
  out["native"] = std::move(native);
  return out;
}

// Kept text a summary compaction stored before it referenced
// `metadata.keepID`; replay still reads it.
Json recent(const Json &value) {
  const Json text = value.value("recent", Json());
  Json rest = omit(value, "recent");
  if (!text.is_string() || text.get<std::string>().empty()) return rest;
  Json metadata = rest.contains("metadata") && isRecord(rest.at("metadata")) ? rest.at("metadata") : Json::object();
  Json merged = Json::object();
  merged["recent"] = text;
  for (const auto &[key, field] : metadata.items()) merged[key] = field;
  rest["metadata"] = std::move(merged);
  return rest;
}

// Result data now merges into the tool's single `native`, as projection does
// for current result events.
Json toolResult(const Json &value) {
  if (!value.contains("providerResultState")) return value;
  Json rest = omit(value, "providerResultState");
  const Json &resultState = value.at("providerResultState");
  if (!isRecord(resultState)) return rest;
  Json native = rest.contains("native") && isRecord(rest.at("native")) ? rest.at("native") : Json::object();
  for (const auto &[key, field] : resultState.items()) native[key] = field;
  rest["native"] = std::move(native);
  return rest;
}

Json content(const Json &value) {
  if (!value.contains("content") || !value.at("content").is_array()) return value;
  Json out = value;
  Json parts = Json::array();
  for (const Json &entry : value.at("content")) parts.push_back(part(entry));
  out["content"] = std::move(parts);
  return out;
}

const std::vector<std::pair<std::string, std::pair<const char *, const char *>>> &renames() {
  static const std::vector<std::pair<std::string, std::pair<const char *, const char *>>> entries = {
      {"session.text.ended", {"state", "native"}},
      {"session.reasoning.started", {"state", "native"}},
      {"session.reasoning.ended", {"state", "native"}},
      {"session.tool.called", {"state", "native"}},
      {"session.step.ended", {"providerState", "native"}},
      {"session.step.failed", {"providerState", "native"}},
      {"session.tool.success", {"resultState", "native"}},
      {"session.tool.failed", {"resultState", "native"}},
  };
  return entries;
}

}  // namespace

Json part(const Json &value) {
  if (!isRecord(value)) return value;
  const Json type = value.value("type", Json());
  if (type == "text" || type == "reasoning") return rename(value, "state", "native");
  // A tool part's own `state` is its lifecycle status, not native data.
  if (type == "tool") return toolResult(rename(value, "providerState", "native"));
  return value;
}

Json event(std::string_view type, const Json &data) {
  if (!isRecord(data)) return data;
  if (type == "session.message.content.updated") return content(data);
  // Messages carry a legacy compaction's kept text; its events have no reader for it.
  if (type == "session.compaction.started") return omit(data, "recent");
  if (type == "session.compaction.ended") return providerContext(omit(rename(data, "providerState", "native"), "recent"));
  for (const auto &[name, entry] : renames()) {
    if (type == name) return rename(data, entry.first, entry.second);
  }
  return data;
}

Json message(const Json &type, const Json &data) {
  if (type == "assistant") return content(rename(data, "providerState", "native"));
  if (type == "compaction") return providerContext(recent(rename(data, "providerState", "native")));
  return data;
}

Json messages(const Json &values) {
  if (!values.is_array()) return values;
  Json out = Json::array();
  for (const Json &value : values) {
    out.push_back(isRecord(value) ? message(value.value("type", Json()), value) : value);
  }
  return out;
}

}  // namespace lazycode::schema::session_legacy
