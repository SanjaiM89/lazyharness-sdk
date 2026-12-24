#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/model.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/tool.hpp"
#include "schema/codec.hpp"

// The request builder behind `ai.request`: ergonomic input normalized into a
// plain LLMRequest. Runtime driving (generate/stream/loop) lives beside the AI
// service once it lands.
namespace lazycode::ai::text {

using Json = lazycode::schema::Json;
using Request = schema::LLMRequest<model::Model>;

// One tool: a built entry, an executable Tool, or a wire definition decoded
// like ToolEntryInput.
using ToolInput = std::variant<schema::ToolEntry, Json, tool::Tool>;
// One message: a built message, or loose input normalized by Message.make.
using MessageInput = std::variant<schema::Message, Json>;

// What `ai.request` takes. Exactly one of `prompt` or `messages` is set.
struct RequestInput : schema::GenerationOptionsFields {
  model::Model model;
  // string | SystemPart | array of SystemPart
  std::optional<Json> system;
  std::vector<ToolInput> tools;
  // A mode string, or a full tool choice.
  std::optional<std::variant<std::string, schema::ToolChoice>> toolChoice;
  std::optional<schema::CachePolicy> cache;
  std::optional<std::string> affinity;
  bool includeRaw = false;

  std::optional<schema::NativeOptions> native;
  std::optional<schema::RequestHttpOptions> http;
  std::optional<std::string> apiKey;

  std::optional<Json> prompt;
  std::vector<MessageInput> messages;
  // True when `tools` was supplied even if empty; `ai.text` rejects any input
  // that declares tools.
  bool toolsProvided = false;
};

// Normalize request input. Throws schema::AIError for invalid input, like
// upstream, and schema::DecodeFailure for malformed message/tool JSON.
Request request(const RequestInput &input);

// A built request is valid input too: it comes back unchanged.
Request request(const Request &input);

}  // namespace lazycode::ai::text
