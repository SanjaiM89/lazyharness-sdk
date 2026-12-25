#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "schema/model.hpp"

namespace lazycode::ai::provider_plugin::claude_context_caps {

inline constexpr std::int64_t contextCap = 432'000;

// provider id -> model id -> model record
struct Catalog {
  std::map<std::string, std::map<std::string, schema::model::Info>> providers;
};

// The largest prompt the model accepts, falling back to context when input is
// unknown and clamping input to context when both are known.
std::int64_t inputWindow(const schema::model::Info::Limit &limit);

// Caps existing Claude-family models whose input window exceeds contextCap.
// Model records are edited in place; absent models and other models are left
// untouched.
void applyPlugin(Catalog &catalog);

}  // namespace lazycode::ai::provider_plugin::claude_context_caps
