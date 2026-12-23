#pragma once

#include <functional>
#include <optional>
#include <string>

#include <asio.hpp>

#include "ai/api.hpp"
#include "ai/protocols/utils/cache.hpp"
#include "ai/route/protocol.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// OpenAI Chat Completions: the request body half. The streaming event decoder
// follows.
namespace lazycode::ai::protocols::openai_chat {

using Json = lazycode::schema::Json;

inline constexpr const char *DEFAULT_BASE_URL = "https://api.openai.com/v1";
inline constexpr const char *PATH = "/chat/completions";

struct LoweringOptions {
  // "base64" | "data-url"
  std::optional<std::string> audioData;
  bool replayReasoningDetails = false;
  std::function<std::optional<lazycode::ai::protocols::utils::cache::CacheControl>(
      const std::optional<schema::CacheHint> &)>
      cacheControl;
  std::function<std::string(const std::string &)> toolCallID;
  // Projects provider-specific fields from the exact source, even when other
  // messages are dropped during lowering.
  std::function<Json(const schema::AssistantMessage &, const Json &)> assistant;
};

// The typed OpenAI options this API maps; every other `native` key is sent.
inline const std::vector<std::string> nativeKeys = {
    "store", "metadata", "safetyIdentifier", "streamOptions", "topLogprobs", "reasoningEffort",
    "reasoningSummary", "include", "textVerbosity", "serviceTier", "truncation", "allowedTools",
    "maxToolCalls", "parallelToolCalls", "contextManagement", "reasoningMode", "reasoningContext"};

asio::awaitable<lazycode::Result<Json, schema::AIError>> fromRequest(const route::Request &request,
                                                                    LoweringOptions options = {});

// One decoded stream event: the parsed JSON payload, or the "[DONE]"
// sentinel. A malformed known shape is an InvalidOutput error.
lazycode::Result<Json, schema::AIError> decodeEvent(const std::string &frame);

// The normalized finish reason. Provider error reasons fail the call.
lazycode::Result<schema::FinishReason, schema::AIError> mapFinishReason(const Json &event,
                                                                       const std::string &reason);

// The provider usage mapped to the inclusive AI.Usage contract: the
// prompt/completion totals pass through and the cached/reasoning subsets are
// kept beside them. nullopt for no usage.
std::optional<schema::Usage> mapUsage(const Json *usage, const std::string &metadataKey, const Json &frame);

route::LanguageProtocol protocol();

// The native API record, with OpenAI's default host.
api::LanguageApi api();

}  // namespace lazycode::ai::protocols::openai_chat
