#include "ai/text.hpp"

#include <set>
#include <string>
#include <utility>

#include "ai/tool_updates.hpp"

namespace lazycode::ai::text {

namespace {

using schema::AIError;
using schema::InvalidRequest;

[[noreturn]] void invalid(const std::string &message) {
  InvalidRequest reason;
  reason.message = message;
  throw AIError{.reason = reason, .partial = std::nullopt};
}

schema::ToolChoice normalizeToolChoice(const std::variant<std::string, schema::ToolChoice> &input) {
  if (const auto *choice = std::get_if<schema::ToolChoice>(&input)) return *choice;
  const auto &value = std::get<std::string>(input);
  if (value == "auto" || value == "none" || value == "required") return schema::ToolChoice{.type = value};
  invalid("Unknown tool choice mode \"" + value + "\"; force a tool with { type: \"tool\", name: \"" + value + "\" }");
}

std::vector<schema::SystemPart> systemParts(const std::optional<Json> &input) {
  if (!input) return {};
  if (input->is_string()) return {schema::SystemPart{.text = input->get<std::string>()}};
  if (input->is_array()) {
    std::vector<schema::SystemPart> out;
    for (const auto &part : *input) out.push_back(lazycode::schema::decodeSync<schema::SystemPart>(part));
    return out;
  }
  return {lazycode::schema::decodeSync<schema::SystemPart>(*input)};
}

schema::ToolEntry toolEntry(const Json &value) {
  if (!value.is_object()) return lazycode::schema::decodeSync<schema::ToolEntry>(value);
  Json normalized = value;
  if (!normalized.contains("type"))
    normalized["type"] = normalized.contains("tools") ? "namespace" : "tool";
  if (normalized["type"] == "namespace" && normalized.contains("tools") && normalized["tools"].is_array()) {
    Json tools = Json::array();
    for (const auto &item : normalized["tools"]) tools.push_back(lazycode::schema::encode(toolEntry(item)));
    normalized["tools"] = std::move(tools);
  }
  return lazycode::schema::decodeSync<schema::ToolEntry>(normalized);
}

std::vector<schema::ToolEntry> toolEntries(const std::vector<ToolInput> &input) {
  std::vector<schema::ToolEntry> out;
  out.reserve(input.size());
  for (const auto &item : input) {
    if (const auto *entry = std::get_if<schema::ToolEntry>(&item)) {
      out.push_back(*entry);
    } else if (const auto *built = std::get_if<tool::Tool>(&item)) {
      out.push_back(tool::definition(*built));
    } else {
      out.push_back(toolEntry(std::get<Json>(item)));
    }
  }
  return out;
}

// Duplicate names are rejected per sibling level; a top-level tool and a
// namespace may share a name.
std::optional<std::string> duplicateTool(const std::vector<schema::ToolEntry> &entries) {
  std::set<std::string> seen;
  for (const auto &entry : entries) {
    const std::string key = std::string(schema::tag(entry)) + ":" + nameOf(entry);
    if (!seen.insert(key).second) return nameOf(entry);
    if (const auto *space = std::get_if<std::shared_ptr<schema::ToolNamespace>>(&entry)) {
      const auto nested = duplicateTool((*space)->tools);
      if (nested) return (*space)->name + "." + *nested;
    }
  }
  return std::nullopt;
}

schema::Message inputMessage(const MessageInput &input) {
  if (const auto *message = std::get_if<schema::Message>(&input)) return *message;
  return schema::makeMessage(std::get<Json>(input));
}

}  // namespace

Request request(const RequestInput &input) {
  if (!input.prompt.has_value() == input.messages.empty())
    invalid("Pass exactly one of `prompt` or `messages`, not both or neither");

  Request out;
  out.model = input.model;
  out.system = systemParts(input.system);
  out.tools = toolEntries(input.tools);
  if (const auto duplicate = duplicateTool(out.tools))
    invalid("Duplicate tool name: " + *duplicate);
  if (input.prompt) {
    out.messages.push_back(schema::user(*input.prompt));
  } else {
    for (const auto &message : input.messages) out.messages.push_back(inputMessage(message));
  }
  if (input.toolChoice) out.toolChoice = normalizeToolChoice(*input.toolChoice);
  static_cast<schema::GenerationOptionsFields &>(out) =
      schema::mergeGeneration({static_cast<const schema::GenerationOptionsFields &>(input)});
  out.native = input.native;
  out.http = input.http;
  out.apiKey = input.apiKey;
  out.cache = input.cache;
  out.affinity = input.affinity;
  out.includeRaw = input.includeRaw;
  return out;
}

Request request(const Request &input) { return input; }

}  // namespace lazycode::ai::text
