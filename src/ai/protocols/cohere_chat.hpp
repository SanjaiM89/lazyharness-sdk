#pragma once

#include <optional>
#include <string>

#include <asio.hpp>

#include "ai/api.hpp"
#include "ai/route/protocol.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Cohere's native v2 Chat protocol: request body lowering and stream decoding.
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

// One decoded stream event as JSON; unknown provider events become
// {"type": "unknown"}, a malformed known one is an InvalidOutput error.
lazycode::Result<Json, schema::AIError> decodeEvent(const std::string &frame);

// The JSON-encoded parser state (lifecycle, pending tools, finished).
Json initialState();

// One event into emitted StreamEvents plus the next state.
asio::awaitable<lazycode::Result<std::pair<Json, std::vector<schema::StreamEvent>>, schema::AIError>> step(
    const Json &state, const Json &event);

// The request-completion signal.
bool terminal(const Json &event);

route::LanguageProtocol protocol();

// The native API record; the provider binds its host and auth.
api::LanguageApi api();

}  // namespace lazycode::ai::protocols::cohere_chat
