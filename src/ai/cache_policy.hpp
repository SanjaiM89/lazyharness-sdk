#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/route/request.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"

// Apply an `LLMRequest.cache` policy by injecting `CacheHint`s onto the parts
// the policy designates. Runs once at compile time, before the per-protocol
// body builder, so the existing inline-hint lowering path handles the rest.
//
// The default `"auto"` shape places breakpoints at the last tool definition,
// the first and last distinct system parts, and the conversation tail. Manual
// `cache: CacheHint` placements on individual parts are preserved and count
// against the model's breakpoint budget; auto only fills remaining slots.
namespace lazycode::ai::cache_policy {

using Json = lazycode::schema::Json;

// What a model's `cache.explicit` says: `true` for breakpoints anywhere, or
// the explicit placement facts.
using Explicit = std::optional<std::variant<bool, schema::Capabilities::CacheExplicit>>;

// The requested cache lifetime, for routes that send it as a request-level
// option instead of on markers.
std::optional<schema::CacheTTL> requestTTL(const route::Request &request);

// Qwen ignores breakpoints on tool definitions and caches tools with the
// system prompt.
inline const schema::Capabilities::CacheExplicit QWEN{
    .targets = std::vector<std::string>{"system", "messages"}};

// The inline markers a gateway model takes, by the upstream its ID names.
Explicit gatewayCache(const std::string &modelID);

// Whether the model takes inline cache markers, and where.
Explicit explicitCache(const route::Request &request);

// `request` with the policy's markers placed.
route::Request applyCachePolicy(const route::Request &request);

// Whether the cache policy places inline markers, which then carry the
// requested lifetime.
bool placesMarkers(const route::Request &request);

}  // namespace lazycode::ai::cache_policy
