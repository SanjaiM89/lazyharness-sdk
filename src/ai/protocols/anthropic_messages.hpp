#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include <asio.hpp>

#include "ai/api.hpp"
#include "ai/protocols/utils/cache.hpp"
#include "ai/route/protocol.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Anthropic Messages: request body lowering. The stream parser follows.
namespace lazycode::ai::protocols::anthropic_messages {

using Json = lazycode::schema::Json;

inline constexpr const char *DEFAULT_BASE_URL = "https://api.anthropic.com/v1";
inline constexpr const char *PATH = "/messages";
inline constexpr double DEFAULT_MAX_TOKENS = 32000;
inline constexpr double MIN_THINKING_BUDGET = 1024;
inline constexpr const char *DEFAULT_EFFORT = "high";

struct ThinkingBlockBinding {
  std::optional<std::string> prefixMismatchBehavior;

  bool operator==(const ThinkingBlockBinding &) const = default;
};

// The wire thinking block: `budgetTokens` normalizes from either input
// spelling, and the budget is fitted under the output limit.
struct Thinking {
  // "enabled" | "adaptive" | "disabled" | "between_tools"
  std::string type;
  std::optional<double> budgetTokens;
  std::optional<std::string> display;
  std::optional<ThinkingBlockBinding> blockBinding;

  bool operator==(const Thinking &) const = default;
};

struct OutputConfig {
  std::optional<std::string> effort;
  // A JSON schema format object, or null.
  std::optional<Json> format;

  bool operator==(const OutputConfig &) const = default;
};

struct ContextEdit {
  std::string type;
  std::optional<Json> trigger;
  std::optional<bool> pauseAfterCompaction;
  std::optional<std::string> instructions;

  bool operator==(const ContextEdit &) const = default;
};

struct ContextManagement {
  std::vector<ContextEdit> edits;

  bool operator==(const ContextManagement &) const = default;
};

// The typed `native` options; unknown keys are ignored, malformed known ones
// are an InvalidRequest.
struct Options {
  std::optional<ContextManagement> contextManagement;
  std::optional<Thinking> thinking;
  std::optional<std::string> effort;
  std::optional<std::string> serviceTier;
  std::optional<std::string> speed;
  std::optional<Json> metadata;
  std::optional<Json> container;
  std::optional<std::string> inferenceGeo;
  std::optional<utils::cache::CacheControl> cacheControl;
  std::optional<OutputConfig> outputConfig;

  bool operator==(const Options &) const = default;
};

lazycode::Result<Options, schema::AIError> decodeOptions(const Json &input);

// The `native` keys this API types; every other key is sent as written.
inline const std::vector<std::string> nativeKeys = {
    "contextManagement", "thinking",  "effort",        "service_tier", "serviceTier",
    "speed",              "metadata",  "container",     "inference_geo", "inferenceGeo",
    "cache_control",      "cacheControl", "output_config", "outputConfig"};

asio::awaitable<lazycode::Result<Json, schema::AIError>> fromRequest(const route::Request &request);

// One decoded SSE event; a frame without `type` becomes an "ignored" event,
// or an "error" event when it carries an error envelope.
lazycode::Result<Json, schema::AIError> decodeEvent(const std::string &frame);

// The JSON-encoded parser state for one response.
Json initialState(const route::Request &request);

// One event into emitted StreamEvents plus the next state.
asio::awaitable<lazycode::Result<std::pair<Json, std::vector<schema::StreamEvent>>, schema::AIError>> step(
    const Json &state, const Json &event);

route::LanguageProtocol protocol();

// The Anthropic Messages API, with the beta-header transport, the version
// header and the `?beta=true` path Anthropic itself uses.
api::LanguageApi api();

// Messages over plain HTTP+SSE (no beta-header transport), for compatible
// hosts. `headers` defaults to the Anthropic version header; pass a function
// returning an empty record to send none.
api::LanguageApi compatibleApi(
    std::optional<route::LanguageProtocol> protocol = std::nullopt,
    std::optional<std::function<std::map<std::string, std::string>()>> headers = std::nullopt);

}  // namespace lazycode::ai::protocols::anthropic_messages
