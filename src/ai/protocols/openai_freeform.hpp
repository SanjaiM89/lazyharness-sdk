#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/protocols/utils/tool_stream.hpp"
#include "ai/route/request.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/tools.hpp"
#include "schema/codec.hpp"
#include "schema/tool.hpp"

// Freeform tools as OpenAI custom tools, shared by Responses and Chat
// Completions: calls keep the normal `{ field: raw }` input everywhere else;
// only the wire carries raw text.
namespace lazycode::ai::protocols::openai_freeform {

using Json = lazycode::schema::Json;
namespace tool_stream = utils::tool_stream;

// The other parameters go on a first line as a JSON object,
// `// @options: {"timeout": 5000}`, then the field's text. It is a JavaScript
// comment, so the line reads naturally before code.
inline constexpr const char *PREFIX = "// @options:";

struct OptionField {
  std::string name;
  Json schema;
  bool required = false;

  bool operator==(const OptionField &) const = default;
};

struct CustomOptions {
  std::vector<OptionField> fields;
  // How to write the line, added to the custom tool's description.
  std::string description;
  // The grammar for the line and the raw text, when the model takes Lark.
  std::optional<std::string> grammar;

  bool operator==(const CustomOptions &) const = default;
};

struct Custom {
  // The tool's required string parameter, which the raw text fills.
  std::string field;
  lazycode::schema::tool::Freeform format;
  std::optional<CustomOptions> options;

  bool operator==(const Custom &) const = default;
};

// How a tool goes out: a custom tool when it declares `freeform` in a format
// the model accepts (`formats`; none when empty), with its required string
// parameter. Other parameters need a grammar for their values, and a raw text
// body when the model can't take Lark; otherwise the tool stays a JSON tool.
std::optional<Custom> resolve(const schema::ToolDefinition &tool,
                              const std::vector<std::string> &formats = {});

// Custom tools in this request, including ones added mid-conversation, by
// flattened tool name.
std::map<std::string, Custom> tools(const route::Request &request);

struct Grammar {
  // "lark" | "regex"
  std::string syntax;
  std::string definition;

  bool operator==(const Grammar &) const = default;
};

// The grammar to send, or nullopt for unconstrained text.
std::optional<Grammar> grammar(const Custom &custom);

// The custom tool's description, with how to write the line when the tool has
// other parameters.
std::string description(const schema::ToolDefinition &tool, const Custom &custom);

// Raw text replayed for a past call: its field after a line for the other
// parameters, or the whole input as JSON when the field is not a string. The
// line the model wrote, saved as `header`, replays as is while it still says
// the same.
std::string toRaw(const Custom &custom, const Json &input, const std::optional<Json> &header = std::nullopt);

struct Parsed {
  std::string input;
  std::optional<std::string> header;

  bool operator==(const Parsed &) const = default;
};

// JSON arguments for a raw call, with its line as `header`. A line that isn't
// a JSON object stays raw text, which fails as malformed JSON; the tool's
// schema checks the rest.
Parsed parse(const std::optional<Custom> &custom, const std::string &raw);

// Streamed raw text is re-encoded as JSON-argument fragments, so the
// tool-input events match a JSON tool's.
std::string streamStart(const std::optional<Custom> &custom, const std::string &raw = "");
std::string streamDelta(const std::string &raw);

template <class Key>
struct Closed {
  tool_stream::State<Key> tools;
  std::vector<schema::StreamEvent> events;
};

// Provider metadata marking a call that arrived as a custom tool call.
Json metadata(const std::string &itemId, bool custom);

// Whether a replayed call keeps its item id: only when it goes out as the type
// it arrived as. The `call_id` always survives.
bool keepsItemID(const std::optional<Json> &native, const std::string &key, bool custom);

namespace detail {

inline std::optional<Json> decodeArguments(const std::string &text) {
  Json value = Json::parse(text, nullptr, false);
  if (value.is_discarded() || !value.is_object()) return std::nullopt;
  return value;
}

inline std::optional<Json> decodeLine(const std::string &header) {
  const std::string prefix = PREFIX;
  if (header.size() < prefix.size()) return std::nullopt;
  return decodeArguments(header.substr(prefix.size()));
}

inline std::string fieldOf(const std::optional<Custom> &custom) { return custom ? custom->field : "input"; }

inline tool_stream::PendingTool settle(const tool_stream::PendingTool &tool,
                                       const std::optional<Custom> &custom, const std::string &metadataKey,
                                       const std::string &raw) {
  const Parsed parsed = parse(custom, raw);
  tool_stream::PendingTool next = tool;
  next.input = parsed.input;
  if (!parsed.header) return next;
  Json native = next.native.value_or(Json::object());
  if (!native.is_object()) native = Json::object();
  Json entry =
      native.contains(metadataKey) && native[metadataKey].is_object() ? native[metadataKey] : Json::object();
  entry["header"] = *parsed.header;
  native[metadataKey] = std::move(entry);
  next.native = std::move(native);
  return next;
}

}  // namespace detail

// Close the JSON fragment of each open custom call, and set its input from the
// raw text. With a `final` raw input that the streamed fragments don't decode
// to, the final one sets the input and the streamed one stays unclosed.
template <class Key>
Closed<Key> close(tool_stream::State<Key> tools, const std::vector<Key> &keys,
                  const std::map<std::string, Custom> &custom, const std::string &metadataKey,
                  const std::optional<std::string> &final = std::nullopt) {
  Closed<Key> result{.tools = std::move(tools), .events = {}};
  for (const auto &key : keys) {
    const auto pending = result.tools.find(key);
    if (pending == result.tools.end()) continue;
    const auto definition = custom.find(pending->second.name);
    const std::optional<Custom> found =
        definition == custom.end() ? std::nullopt : std::optional<Custom>(definition->second);
    std::optional<std::string> streamed;
    if (const auto decoded = detail::decodeArguments(pending->second.input + "\"}"); decoded) {
      const auto value = decoded->find(detail::fieldOf(found));
      if (value != decoded->end() && value->is_string()) streamed = value->template get<std::string>();
    }
    if (final && streamed != final) {
      result.tools[key] = detail::settle(pending->second, found, metadataKey, *final);
      continue;
    }
    auto appended = tool_stream::append(result.tools, key, "\"}");
    if (!appended) continue;
    result.tools = appended->tools;
    if (streamed) result.tools[key] = detail::settle(appended->tool, found, metadataKey, *streamed);
    for (auto &event : appended->events) result.events.push_back(std::move(event));
  }
  return result;
}

}  // namespace lazycode::ai::protocols::openai_freeform
