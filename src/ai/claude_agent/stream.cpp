#include "ai/claude_agent/stream.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>
#include <utility>

#include "ai/claude_agent/tools/names.hpp"
#include "schema/provider.hpp"

namespace lazycode::ai::claude_agent::stream {

namespace {

const Json *field(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

std::optional<std::string> stringField(const Json &object, const char *key) {
  if (!object.is_object()) return std::nullopt;
  const auto found = object.find(key);
  if (found == object.end() || !found->is_string()) return std::nullopt;
  return found->get<std::string>();
}

std::optional<int64_t> intField(const Json &object, const char *key) {
  if (!object.is_object()) return std::nullopt;
  const auto found = object.find(key);
  if (found == object.end() || !found->is_number()) return std::nullopt;
  const double value = found->get<double>();
  if (!std::isfinite(value)) return std::nullopt;
  return static_cast<int64_t>(value);
}

bool truthy(const Json *value) {
  if (value == nullptr) return false;
  if (value->is_null()) return false;
  if (value->is_boolean()) return value->get<bool>();
  if (value->is_string()) return !value->get<std::string>().empty();
  if (value->is_number()) return value->get<double>() != 0;
  return true;
}

bool topLevel(const Json &message) {
  const auto parent = message.find("parent_tool_use_id");
  return parent != message.end() && parent->is_null();
}

usage::Usage parseUsage(const Json *object) {
  usage::Usage out;
  if (object == nullptr || !object->is_object()) return out;
  out.input_tokens = intField(*object, "input_tokens");
  out.cache_read_input_tokens = intField(*object, "cache_read_input_tokens");
  out.cache_creation_input_tokens = intField(*object, "cache_creation_input_tokens");
  out.output_tokens = intField(*object, "output_tokens");
  if (const Json *details = field(*object, "output_tokens_details"); details != nullptr && details->is_object()) {
    out.output_tokens_details = usage::Details{intField(*details, "thinking_tokens")};
  }
  return out;
}

std::string blockID(const std::string &messageID, int index) {
  return messageID + ":" + std::to_string(index);
}

}  // namespace

std::string_view type(const Part &part) {
  return std::visit(
      [](const auto &item) -> std::string_view {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, ResponseMetadata>) return "response-metadata";
        if constexpr (std::is_same_v<T, TextStart>) return "text-start";
        if constexpr (std::is_same_v<T, TextDelta>) return "text-delta";
        if constexpr (std::is_same_v<T, TextEnd>) return "text-end";
        if constexpr (std::is_same_v<T, ReasoningStart>) return "reasoning-start";
        if constexpr (std::is_same_v<T, ReasoningDelta>) return "reasoning-delta";
        if constexpr (std::is_same_v<T, ReasoningEnd>) return "reasoning-end";
        if constexpr (std::is_same_v<T, ToolCall>) return "tool-call";
        if constexpr (std::is_same_v<T, Finish>) return "finish";
        if constexpr (std::is_same_v<T, Error>) return "error";
      },
      part);
}

std::string message(const Error &part) {
  return std::visit(
      [](const auto &cause) -> std::string {
        using T = std::decay_t<decltype(cause)>;
        if constexpr (std::is_same_v<T, error::Failure>) return cause.message;
        else return cause.message();
      },
      part.error);
}

Converter::Converter(std::vector<std::string> tools, error::Options options)
    : tools_(std::move(tools)), failure_(std::move(options)) {}

std::optional<Json> Converter::finishMetadata() const {
  if (!rateLimit_) return std::nullopt;
  Json inner = Json::object();
  inner["rateLimit"] = *rateLimit_;
  Json out = Json::object();
  out[std::string(::lazycode::schema::provider::ids::claudeAgent)] = std::move(inner);
  return out;
}

std::vector<Part> Converter::operator()(const Json &message) {
  std::vector<Part> parts;
  const std::optional<error::Failure> failure = failure_(message);
  // A spent plan is typed, so clients read the failure's kind and its reset
  // from the error instead of its text. Quota failures are never retried.
  if (failure && failure->limited) {
    schema::QuotaExceeded quota;
    quota.message = failure->message;
    quota.body = failure->body;
    if (failure->retryAfterMs) {
      const int64_t wait = std::max<int64_t>(0, *failure->retryAfterMs);
      quota.retryAfterMs = static_cast<uint32_t>(
          std::min<int64_t>(wait, std::numeric_limits<uint32_t>::max()));
    }
    schema::AIError typed{schema::AIErrorReason{std::move(quota)}, std::nullopt};
    parts.push_back(Error{std::move(typed)});
    return parts;
  }
  if (failure) {
    parts.push_back(Error{*failure});
    return parts;
  }

  const std::optional<std::string> messageType = stringField(message, "type");
  if (messageType == std::optional<std::string>("rate_limit_event")) {
    const Json *info = field(message, "rate_limit_info");
    if (truthy(info)) rateLimit_ = *info;
    else rateLimit_.reset();
  }

  if (messageType == std::optional<std::string>("stream_event") && topLevel(message)) {
    const Json *event = field(message, "event");
    const std::optional<std::string> eventType = event ? stringField(*event, "type") : std::nullopt;
    if (event != nullptr && eventType == std::optional<std::string>("message_start")) {
      const Json *body = field(*event, "message");
      if (body != nullptr) {
        messageID_ = stringField(*body, "id").value_or("");
        metadata_.reset();
        streamed_.insert(messageID_);
        usage_.update(messageID_, parseUsage(field(*body, "usage")));
        parts.push_back(ResponseMetadata{messageID_, stringField(*body, "model").value_or("")});
      }
    } else if (event != nullptr && eventType == std::optional<std::string>("content_block_start")) {
      const Json *block = field(*event, "content_block");
      const int index = static_cast<int>(intField(*event, "index").value_or(0));
      const std::string id = blockID(messageID_, index);
      if (block != nullptr) {
        const std::optional<std::string> blockType = stringField(*block, "type");
        if (blockType == std::optional<std::string>("text")) {
          blocks_[index] = "text";
          parts.push_back(TextStart{id});
          const std::string text = stringField(*block, "text").value_or("");
          if (!text.empty()) parts.push_back(TextDelta{id, text});
        } else if (blockType == std::optional<std::string>("thinking")) {
          blocks_[index] = "reasoning";
          parts.push_back(ReasoningStart{id});
          const std::string thinking = stringField(*block, "thinking").value_or("");
          if (!thinking.empty()) parts.push_back(ReasoningDelta{id, thinking});
        }
      }
    } else if (event != nullptr && eventType == std::optional<std::string>("content_block_delta")) {
      const Json *delta = field(*event, "delta");
      const int index = static_cast<int>(intField(*event, "index").value_or(0));
      const std::string id = blockID(messageID_, index);
      if (delta != nullptr) {
        const std::optional<std::string> deltaType = stringField(*delta, "type");
        if (deltaType == std::optional<std::string>("text_delta")) {
          parts.push_back(TextDelta{id, stringField(*delta, "text").value_or("")});
        } else if (deltaType == std::optional<std::string>("thinking_delta")) {
          const std::string thinking = stringField(*delta, "thinking").value_or("");
          if (!thinking.empty()) parts.push_back(ReasoningDelta{id, thinking});
        }
      }
    } else if (event != nullptr && eventType == std::optional<std::string>("content_block_stop")) {
      const int index = static_cast<int>(intField(*event, "index").value_or(0));
      const auto kind = blocks_.find(index);
      if (kind != blocks_.end()) {
        const std::string id = blockID(messageID_, index);
        if (kind->second == "text") parts.push_back(TextEnd{id, metadata_});
        else parts.push_back(ReasoningEnd{id, metadata_});
        blocks_.erase(kind);
      }
    } else if (event != nullptr && eventType == std::optional<std::string>("message_delta")) {
      usage_.update(messageID_, parseUsage(field(*event, "usage")));
    } else if (event != nullptr && eventType == std::optional<std::string>("message_stop")) {
      // Must match ClaudeSession.readStep's tool boundary, or the step ends
      // without a finish event.
      if (calledTools_) {
        parts.push_back(Finish{schema::FinishDetails{schema::FinishReason::tool_calls, std::nullopt, "tool_use"},
                               usage_.snapshot(), finishMetadata()});
      }
    }
  }

  if (messageType == std::optional<std::string>("assistant") && topLevel(message)) {
    // Synthetic API errors are diagnostics, not assistant answers.
    if (truthy(field(message, "error"))) return parts;
    Json metadata = Json::object();
    metadata[std::string(::lazycode::schema::provider::ids::claudeAgent)] =
        Json{{"sessionID", stringField(message, "session_id").value_or("")},
             {"messageID", stringField(message, "uuid").value_or("")}};
    metadata_ = metadata;
    const Json *body = field(message, "message");
    const std::string bodyID = body ? stringField(*body, "id").value_or("") : std::string();
    if (body != nullptr) usage_.update(bodyID, parseUsage(field(*body, "usage")));
    const Json *content = body ? field(*body, "content") : nullptr;
    if (content != nullptr && content->is_array()) {
      for (const auto &block : *content) {
        const auto blockType = stringField(block, "type");
        if (blockType != std::optional<std::string>("tool_use")) continue;
        const auto toolName = tools::names::original(stringField(block, "name").value_or(""), tools_);
        if (!toolName) continue;
        calledTools_ = true;
        const Json *input = field(block, "input");
        parts.push_back(ToolCall{stringField(block, "id").value_or(""), *toolName,
                                 input != nullptr ? input->dump() : std::string("null"), metadata_});
      }
      // Complete assistant messages repeat streamed content. Only use them when
      // nothing was streamed.
      if (!streamed_.contains(bodyID)) {
        const std::string uuid = stringField(message, "uuid").value_or("");
        for (size_t index = 0; index < content->size(); ++index) {
          const Json &block = (*content)[index];
          const std::string id = uuid + ":" + std::to_string(index);
          const auto blockType = stringField(block, "type");
          if (blockType == std::optional<std::string>("text")) {
            parts.push_back(TextStart{id});
            parts.push_back(TextDelta{id, stringField(block, "text").value_or("")});
            parts.push_back(TextEnd{id, metadata_});
          } else if (blockType == std::optional<std::string>("thinking")) {
            parts.push_back(ReasoningStart{id});
            parts.push_back(ReasoningDelta{id, stringField(block, "thinking").value_or("")});
            parts.push_back(ReasoningEnd{id, std::nullopt});
          }
        }
      }
    }
  }

  if (messageType == std::optional<std::string>("result")) {
    const auto turns = intField(message, "num_turns");
    if (turns && *turns == 1) usage_.result(parseUsage(field(message, "usage")));
    const std::optional<std::string> stop = stringField(message, "stop_reason");
    const schema::FinishReason reason =
        stop == std::optional<std::string>("max_tokens") ? schema::FinishReason::length : schema::FinishReason::stop;
    parts.push_back(Finish{schema::FinishDetails{reason, std::nullopt, stop}, usage_.snapshot(), finishMetadata()});
  }

  return parts;
}

Converter make(std::vector<std::string> tools, error::Options options) {
  return Converter(std::move(tools), std::move(options));
}

}  // namespace lazycode::ai::claude_agent::stream
