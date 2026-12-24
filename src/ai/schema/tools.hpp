#pragma once

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/schema/options.hpp"
#include "schema/codec.hpp"
#include "schema/tool.hpp"

namespace lazycode::ai::schema {

// A tool result on the wire: JSON, text, an error, or rich content.
struct ToolResultJson {
  Json value;
  // Unknown fields carried by a dynamically produced canonical result.
  std::optional<Json> extra;

  bool operator==(const ToolResultJson &) const = default;
};
struct ToolResultText {
  Json value;
  std::optional<Json> extra;

  bool operator==(const ToolResultText &) const = default;
};
struct ToolResultError {
  Json value;
  std::optional<Json> extra;

  bool operator==(const ToolResultError &) const = default;
};
struct ToolResultContent {
  std::vector<lazycode::schema::tool::Content> value;
  std::optional<Json> extra;

  bool operator==(const ToolResultContent &) const = default;
};

using ToolResultValue = std::variant<ToolResultJson, ToolResultText, ToolResultError, ToolResultContent>;

// The `type` discriminator of a tool result value.
std::string_view tag(const ToolResultValue &value);

// Defined by utils/tool-result.ts: a string is text, anything else JSON.
ToolResultValue defaultToolResultValue(const Json &value);

// Normalizes a raw value: an already-canonical result is returned, otherwise
// the requested type (or the default) wraps it.
ToolResultValue makeToolResultValue(const Json &value, std::optional<std::string> type = std::nullopt);

bool isToolResultValue(const Json &value);

// Raw-text wire encoding for a tool with exactly one required string
// parameter, or the one its `field` names among others.
using Freeform = lazycode::schema::tool::Freeform;

struct ToolDefinitionInput {
  std::string name;
  std::string description;
  JsonSchema inputSchema;
  std::optional<JsonSchema> outputSchema;
  std::optional<Freeform> freeform;
  std::optional<CacheHint> cache;
  std::optional<Json> native;
  // The tool may answer after the model moves on.
  std::optional<bool> async;

  bool operator==(const ToolDefinitionInput &) const = default;
};

struct ToolDefinition : ToolDefinitionInput {
  std::string type = "tool";

  bool operator==(const ToolDefinition &) const = default;
};

ToolDefinition makeToolDefinition(const ToolDefinitionInput &input);

// Normalize tool definition input into the canonical ToolDefinition.
ToolDefinition make(const ToolDefinition &input);
ToolDefinition make(const ToolDefinitionInput &input);

// The parameter a freeform call fills, when it is a required string: the one
// the format's `field` names, otherwise the input schema's only property.
std::optional<std::string> freeformField(const JsonSchema &schema, const std::optional<Freeform> &freeform);

struct ToolNamespace;

using ToolEntry = std::variant<ToolDefinition, std::shared_ptr<ToolNamespace>>;

struct ToolNamespace {
  std::string type = "namespace";
  std::string name;
  std::optional<std::string> description;
  std::vector<ToolEntry> tools;

  bool operator==(const ToolNamespace &) const = default;
};

struct ToolNamespaceInput {
  std::string name;
  std::optional<std::string> description;
  std::vector<ToolEntry> tools;
};

ToolNamespace makeToolNamespace(const ToolNamespaceInput &input);

// The `type` discriminator of a tool entry: "tool" or "namespace".
std::string_view tag(const ToolEntry &entry);

}  // namespace lazycode::ai::schema

namespace lazycode::schema {

template <>
struct Codec<lazycode::ai::schema::ToolResultValue> {
  static lazycode::ai::schema::ToolResultValue decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ToolResultValue &value);
};

template <>
struct Codec<lazycode::ai::schema::ToolDefinition> {
  static lazycode::ai::schema::ToolDefinition decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ToolDefinition &value);
};

template <>
struct Codec<lazycode::ai::schema::ToolNamespace> {
  static lazycode::ai::schema::ToolNamespace decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ToolNamespace &value);
};

template <>
struct Codec<lazycode::ai::schema::ToolEntry> {
  static lazycode::ai::schema::ToolEntry decode(const Json &value);
  static Json encode(const lazycode::ai::schema::ToolEntry &value);
};

}  // namespace lazycode::schema
