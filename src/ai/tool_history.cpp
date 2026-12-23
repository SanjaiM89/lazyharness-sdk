#include "ai/tool_history.hpp"

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace lazycode::ai::tool_history {

namespace {

using schema::Message;

constexpr const char *kEmptyToolOutput = "(no tool output)";
constexpr const char *kMissingToolResult = "Tool result missing";

bool providerExecuted(const std::optional<bool> &flag) { return flag.value_or(false); }

bool emptyString(const lazycode::schema::Json &value) {
  return value.is_string() && value.get<std::string>().empty();
}

schema::ToolResultPart normalizeToolResult(const schema::ToolResultPart &part,
                                           const std::optional<schema::ToolCallPart> &call) {
  schema::ToolResultPart named = part;
  // A matching call is the complete tool identity.
  if (call.has_value() && (named.name != call->name || named.nameSpace != call->nameSpace)) {
    named.name = call->name;
    named.nameSpace = call->nameSpace;
  }

  if (auto *text = std::get_if<schema::ToolResultText>(&named.result)) {
    if (emptyString(text->value)) named.result = schema::ToolResultText{lazycode::schema::Json(kEmptyToolOutput)};
    return named;
  }
  if (auto *error = std::get_if<schema::ToolResultError>(&named.result)) {
    if (emptyString(error->value)) named.result = schema::ToolResultError{lazycode::schema::Json(kEmptyToolOutput)};
    return named;
  }
  if (auto *json = std::get_if<schema::ToolResultJson>(&named.result)) {
    // undefined is not representable in JSON, so an absent value arrives as
    // null; an explicit JSON null normalizes the same way.
    if (json->value.is_null()) named.result = schema::ToolResultText{lazycode::schema::Json(kEmptyToolOutput)};
    return named;
  }

  const auto &content = std::get<schema::ToolResultContent>(named.result);
  std::vector<lazycode::schema::tool::Content> kept;
  for (const auto &item : content.value) {
    const auto *text = std::get_if<lazycode::schema::tool::TextContent>(&item);
    if (text != nullptr && text->text.empty()) continue;
    kept.push_back(item);
  }
  if (kept.empty()) {
    named.result = schema::ToolResultText{lazycode::schema::Json(kEmptyToolOutput)};
  } else if (kept.size() != content.value.size()) {
    named.result = schema::ToolResultContent{std::move(kept)};
  }
  return named;
}

// Drops a tool message whose content normalizes away entirely.
std::optional<Message> normalizeToolMessage(const schema::ToolMessage &message,
                                            std::vector<schema::ToolCallPart> &pending, bool &changed) {
  std::vector<schema::ToolResultPart> content;
  for (const auto &part : message.content) {
    if (providerExecuted(part.providerExecuted)) {
      content.push_back(part);
      continue;
    }
    std::optional<schema::ToolCallPart> call;
    for (auto it = pending.begin(); it != pending.end(); ++it) {
      if (it->id == part.id) {
        call = *it;
        pending.erase(it);
        break;
      }
    }
    auto normalized = normalizeToolResult(part, call);
    if (!(normalized == part)) changed = true;
    content.push_back(std::move(normalized));
  }
  if (content.empty()) {
    changed = true;
    return std::nullopt;
  }
  if (content.size() == message.content.size()) {
    bool same = true;
    for (std::size_t index = 0; index < content.size(); ++index) {
      if (!(content[index] == message.content[index])) {
        same = false;
        break;
      }
    }
    if (same) return Message{message};
  }
  schema::ToolMessage updated = message;
  updated.content = std::move(content);
  return Message{std::move(updated)};
}

schema::ToolMessage missingToolResults(const std::vector<schema::ToolCallPart> &calls) {
  schema::ToolMessage message;
  for (const auto &call : calls) {
    schema::ToolResultPart part;
    part.id = call.id;
    part.name = call.name;
    part.nameSpace = call.nameSpace;
    part.result = schema::ToolResultError{lazycode::schema::Json(kMissingToolResult)};
    message.content.push_back(std::move(part));
  }
  return message;
}

}  // namespace

std::vector<Message> normalizeToolHistory(const std::vector<Message> &messages) {
  std::vector<Message> normalized;
  bool changed = false;
  // Insertion order matters, so a vector stands in for JavaScript's Map.
  std::vector<schema::ToolCallPart> pending;
  // System updates cannot sit between a tool call and its results, so they
  // wait until every pending call is answered.
  std::vector<Message> held;

  const auto releaseHeld = [&]() {
    if (!pending.empty()) return;
    normalized.insert(normalized.end(), held.begin(), held.end());
    held.clear();
  };
  const auto appendMissingResults = [&]() {
    if (!pending.empty()) {
      normalized.push_back(missingToolResults(pending));
      changed = true;
    }
    pending.clear();
    releaseHeld();
  };

  for (const auto &message : messages) {
    const std::string_view role = schema::role(message);
    if (role == "user" || role == "assistant") appendMissingResults();

    if (role == "tool") {
      if (auto tool = normalizeToolMessage(std::get<schema::ToolMessage>(message), pending, changed))
        normalized.push_back(std::move(*tool));
      releaseHeld();
      continue;
    }

    if (role == "system" && !pending.empty()) {
      // The update moves after the pending results, so the order changes.
      held.push_back(message);
      changed = true;
      continue;
    }

    normalized.push_back(message);
    if (role != "assistant") continue;
    for (const auto &part : std::get<schema::AssistantMessage>(message).content) {
      const auto *call = std::get_if<schema::ToolCallPart>(&part);
      if (call == nullptr || providerExecuted(call->providerExecuted)) continue;
      auto found = pending.begin();
      for (; found != pending.end(); ++found) {
        if (found->id == call->id) break;
      }
      if (found == pending.end()) pending.push_back(*call);
      else *found = *call;
    }
  }
  appendMissingResults();

  return changed ? normalized : messages;
}

}  // namespace lazycode::ai::tool_history
