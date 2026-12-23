#pragma once

#include <optional>
#include <string>

#include <asio.hpp>

#include "ai/api.hpp"
#include "ai/route/protocol.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Cohere's native v2 Chat protocol: the request body half. The stream decoder
// follows with the event codec.
namespace lazycode::ai::protocols::cohere_chat {

using Json = lazycode::schema::Json;

inline constexpr const char *DEFAULT_BASE_URL = "https://api.cohere.com/v2";

struct Thinking {
  std::optional<std::string> type;
  std::optional<double> tokenBudget;
};

struct Options {
  std::optional<Thinking> thinking;
};

// The `native` options, validated like the upstream schema: unknown keys are
// ignored, a thinking type is enabled/disabled, and a budget is a positive
// integer.
lazycode::Result<Options, schema::AIError> decodeOptions(const Json &input);

asio::awaitable<lazycode::Result<Json, schema::AIError>> fromRequest(const route::Request &request);

route::LanguageProtocol protocol();

// The native API record, with Cohere's default host.
api::LanguageApi api();

}  // namespace lazycode::ai::protocols::cohere_chat
