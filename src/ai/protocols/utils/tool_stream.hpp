#pragma once

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/protocols/shared.hpp"
#include "ai/protocols/utils/partial_json.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/options.hpp"
#include "util/result.hpp"

// Streamed tool calls: providers emit a tool's identity and JSON argument text
// across separate chunks; this accumulates them and emits the public events.
namespace lazycode::ai::protocols::utils::tool_stream {

using shared::ToolAccumulator;

// One pending streamed tool call. `input` is the raw JSON string collected so
// far, not the parsed object.
struct PendingTool : ToolAccumulator {
  std::optional<bool> providerExecuted;
  std::optional<schema::NativeMetadata> native;
};

// Sparse parser state keyed by the provider's stream-local tool identifier:
// a content index or an item id, not the final tool-call id.
template <class Key>
using State = std::map<Key, PendingTool>;

// The next state, the updated tool and the events the append produced.
template <class Key>
struct AppendOutcome {
  State<Key> tools;
  PendingTool tool;
  std::vector<schema::StreamEvent> events;
};

// A finalized tool call's outcome: the call or the error event for its input.
using ToolCallOutcome = std::variant<schema::ToolCall, schema::ToolInputError>;

template <class Key>
struct FinishOutcome {
  State<Key> tools;
  std::vector<schema::StreamEvent> events;
};

// A streamed argument delta: identity may arrive only on the first one.
struct Delta {
  std::optional<std::string> id;
  std::optional<std::string> name;
  std::string text;
  std::optional<schema::NativeMetadata> native;
};

// Create empty accumulator state for one provider stream.
template <class Key>
State<Key> empty() {
  return {};
}

// Whether an append failed.
template <class Key>
bool isError(const lazycode::Result<AppendOutcome<Key>, schema::AIError> &result) {
  return !result.hasValue();
}

namespace detail {

template <class Key>
State<Key> withTool(State<Key> tools, const Key &key, PendingTool tool) {
  tools[key] = std::move(tool);
  return tools;
}

template <class Key>
State<Key> withoutTool(State<Key> tools, const Key &key) {
  tools.erase(key);
  return tools;
}

inline std::optional<bool> executed(const std::optional<bool> &value) {
  return value == true ? std::optional<bool>(true) : std::nullopt;
}

inline schema::StreamEvent inputStart(const PendingTool &tool) {
  return schema::stream_event::toolInputStart(
      schema::ToolInputStart{tool.id, tool.name, tool.nameSpace, executed(tool.providerExecuted), tool.native});
}

inline schema::StreamEvent inputDelta(const PendingTool &tool, const std::string &text) {
  schema::ToolInputDelta delta;
  delta.id = tool.id;
  delta.name = tool.name;
  delta.nameSpace = tool.nameSpace;
  delta.text = text;
  try {
    delta.input = partial_json::parse(tool.input);
  } catch (const std::exception &) {
    delta.input = lazycode::schema::Json::object();
  }
  return schema::stream_event::toolInputDelta(std::move(delta));
}

// The completed call, or the input error a local tool reports instead.
inline lazycode::Result<ToolCallOutcome, schema::AIError> toolCall(const std::string &route,
                                                                   const PendingTool &tool,
                                                                   const std::optional<std::string> &inputOverride) {
  using Outcome = lazycode::Result<ToolCallOutcome, schema::AIError>;
  const std::string raw = inputOverride.value_or(tool.input);
  auto parsed = shared::parseToolInput(route, tool.name, raw);
  if (parsed) {
    schema::ToolCall call;
    call.id = tool.id;
    call.name = tool.name;
    call.nameSpace = tool.nameSpace;
    call.input = std::move(parsed).value();
    call.providerExecuted = executed(tool.providerExecuted);
    call.native = tool.native;
    return Outcome::ok(ToolCallOutcome(std::move(call)));
  }
  if (tool.providerExecuted == true) return Outcome::err(parsed.error());
  return Outcome::ok(ToolCallOutcome(
      schema::ToolInputError{tool.id, tool.name, tool.nameSpace, raw}));
}

inline std::vector<schema::StreamEvent> finishEvents(const PendingTool &tool,
                                                    const ToolCallOutcome &event) {
  std::vector<schema::StreamEvent> events;
  events.push_back(schema::stream_event::toolInputEnd(
      schema::ToolInputEnd{tool.id, tool.name, tool.nameSpace, tool.native}));
  std::visit([&events](const auto &item) { events.push_back(schema::StreamEvent(item)); }, event);
  return events;
}

template <class Key>
AppendOutcome<Key> appendTool(State<Key> tools, const Key &key, PendingTool tool, const std::string &text) {
  std::vector<schema::StreamEvent> events;
  if (tools.find(key) == tools.end()) events.push_back(inputStart(tool));
  if (!text.empty()) events.push_back(inputDelta(tool, text));
  AppendOutcome<Key> outcome;
  outcome.tools = withTool(std::move(tools), key, tool);
  outcome.tool = std::move(tool);
  outcome.events = std::move(events);
  return outcome;
}

}  // namespace detail

// Register a tool call whose start event arrived before any argument deltas.
template <class Key>
State<Key> start(State<Key> tools, const Key &key, PendingTool tool) {
  return detail::withTool(std::move(tools), key, std::move(tool));
}

// Append a streamed argument delta, starting the tool if this provider
// encodes identity on the first delta instead of a separate start event.
template <class Key>
lazycode::Result<AppendOutcome<Key>, schema::AIError> appendOrStart(const std::string &route,
                                                                   State<Key> tools, const Key &key,
                                                                   const Delta &delta,
                                                                   const std::string &missingToolMessage) {
  using Outcome = lazycode::Result<AppendOutcome<Key>, schema::AIError>;
  const auto current = tools.find(key);
  const bool exists = current != tools.end();
  const std::string id = exists ? current->second.id : delta.id.value_or("");
  const std::string name = exists ? current->second.name : delta.name.value_or("");
  // JavaScript treats an empty string as missing here too.
  if (id.empty() || name.empty()) return Outcome::err(shared::eventError(route, missingToolMessage));

  PendingTool tool;
  tool.id = id;
  tool.name = name;
  tool.nameSpace = exists ? current->second.nameSpace : std::nullopt;
  tool.input = (exists ? current->second.input : std::string()) + delta.text;
  tool.providerExecuted = exists ? current->second.providerExecuted : std::nullopt;
  tool.native = exists && current->second.native ? current->second.native : delta.native;

  if (exists && delta.text.empty() && current->second.id == id && current->second.name == name) {
    return Outcome::ok(AppendOutcome<Key>{std::move(tools), current->second, {}});
  }
  return Outcome::ok(detail::appendTool(std::move(tools), key, std::move(tool), delta.text));
}

// Append argument text to a started tool; nullopt when none is open under
// `key`.
template <class Key>
std::optional<AppendOutcome<Key>> append(State<Key> tools, const Key &key, const std::string &text) {
  const auto current = tools.find(key);
  if (current == tools.end()) return std::nullopt;
  if (text.empty()) return AppendOutcome<Key>{std::move(tools), current->second, {}};
  PendingTool tool = current->second;
  tool.input += text;
  return detail::appendTool(std::move(tools), key, std::move(tool), text);
}

// Append argument text to a tool that must already have been started.
template <class Key>
lazycode::Result<AppendOutcome<Key>, schema::AIError> appendExisting(const std::string &route,
                                                                    State<Key> tools, const Key &key,
                                                                    const std::string &text,
                                                                    const std::string &missingToolMessage) {
  using Outcome = lazycode::Result<AppendOutcome<Key>, schema::AIError>;
  auto outcome = append(std::move(tools), key, text);
  if (!outcome) return Outcome::err(shared::eventError(route, missingToolMessage));
  return Outcome::ok(std::move(*outcome));
}

// Finalize one pending call: parse the accumulated raw JSON, remove it from
// state, and reject malformed local arguments without repairing them. Missing
// keys are a no-op. `input` is an authoritative final value when the provider
// sends one.
template <class Key>
lazycode::Result<FinishOutcome<Key>, schema::AIError> finish(const std::string &route, State<Key> tools,
                                                            const Key &key,
                                                            const std::optional<std::string> &input = std::nullopt) {
  using Outcome = lazycode::Result<FinishOutcome<Key>, schema::AIError>;
  const auto found = tools.find(key);
  if (found == tools.end()) return Outcome::ok(FinishOutcome<Key>{std::move(tools), {}});
  const PendingTool tool = found->second;
  tools.erase(found);
  auto outcome = detail::toolCall(route, tool, input);
  if (!outcome) return Outcome::err(std::move(outcome).error());
  return Outcome::ok(FinishOutcome<Key>{std::move(tools), detail::finishEvents(tool, outcome.value())});
}

// Finalize every pending call, in key order.
template <class Key>
lazycode::Result<FinishOutcome<Key>, schema::AIError> finishAll(const std::string &route, State<Key> tools) {
  using Outcome = lazycode::Result<FinishOutcome<Key>, schema::AIError>;
  std::vector<schema::StreamEvent> events;
  for (const auto &[key, tool] : tools) {
    auto outcome = detail::toolCall(route, tool, std::nullopt);
    if (!outcome) return Outcome::err(std::move(outcome).error());
    for (auto &event : detail::finishEvents(tool, outcome.value())) events.push_back(std::move(event));
  }
  return Outcome::ok(FinishOutcome<Key>{State<Key>{}, std::move(events)});
}

}  // namespace lazycode::ai::protocols::utils::tool_stream
