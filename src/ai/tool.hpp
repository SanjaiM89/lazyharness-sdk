#pragma once

#include <asio.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ai/schema/errors.hpp"
#include "ai/schema/tools.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// The tool model: a named model-visible schema paired with decoding, execution,
// output validation and projection back to canonical model content.
namespace lazycode::ai::tool {

using Json = lazycode::schema::Json;
using DecodeResult = lazycode::Result<Json, lazycode::schema::DecodeError>;

using DecodeFn = std::function<DecodeResult(const Json &)>;
using EncodeFn = std::function<DecodeResult(const Json &)>;

struct ExecuteContext {
  std::string id;
  std::string name;
  std::optional<std::string> nameSpace;
};

struct ModelOutputInput {
  std::string id;
  Json input;
  Json output;
};

using ToModelOutput =
    std::function<std::optional<std::vector<lazycode::schema::tool::Content>>(const ModelOutputInput &)>;

// Execute returns a value or a ToolFailure; throwing is treated as a
// ToolFailure with the exception's message.
using Execute = std::function<asio::awaitable<lazycode::Result<Json, schema::ToolFailure>>(
    const Json &, const ExecuteContext &)>;

// What a tool's fields compile to. `decode`/`encode` fail with schema decode
// errors; `legacyResult` is true for a raw JSON-Schema tool without
// toModelOutput, whose canonical result values pass through untouched.
struct CompiledTool {
  DecodeFn decode;
  EncodeFn encode;
  bool legacyResult = true;
  schema::ToolDefinition definition;
};

struct Tool {
  std::string name;
  std::string description;
  Json inputSchema;
  std::optional<Json> outputSchema;
  std::optional<schema::Freeform> freeform;
  std::optional<bool> async;
  std::shared_ptr<CompiledTool> compiled;
  Execute execute;
  ToModelOutput toModelOutput;
};

// Configuration accepted by `build`. With `typed = false`, `input` (and an
// optional raw `output` schema) is a raw JSON Schema and values pass through
// untouched. With `typed = true`, the schemas describe decoded/encoded values:
// input decoding and output encoding validate against them unless a custom
// codec is supplied.
struct Config {
  std::string name;
  std::string description;
  Json input;
  std::optional<Json> output;
  std::optional<schema::Freeform> freeform;
  std::optional<bool> async;
  bool typed = false;
  DecodeFn decodeInput;
  EncodeFn encodeOutput;
  Execute execute;
  ToModelOutput toModelOutput;
};

// Validates a value against the supported JSON Schema subset and returns the
// normalized value (filling property defaults). Fails with a schema decode
// error whose message names the failing path.
DecodeResult validateSchema(const Json &schema, const Json &value);

// Builds a tool, compiling its codecs and definition immediately. Throws
// std::invalid_argument when a freeform format does not name a required string
// parameter.
Tool build(const Config &config);

// The compiled codecs and definition, cached on the tool.
const CompiledTool &compiled(const Tool &tool);

// The wire definition for a tool.
schema::ToolDefinition definition(const Tool &tool);
std::vector<schema::ToolDefinition> toDefinitions(const std::vector<Tool> &tools);

// The result for encoded output: toModelOutput content, a string as text, or
// JSON. An empty content array stays empty content.
schema::ToolResultValue project(const Tool &tool, const Json &input, const std::string &id, const Json &output);

}  // namespace lazycode::ai::tool
