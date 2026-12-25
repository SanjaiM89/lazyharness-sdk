#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "schema/model.hpp"

namespace lazycode::ai::provider_plugin::openai_context_caps {

inline constexpr std::int64_t legacyInput = 272'000;
inline constexpr std::int64_t currentInput = 500'000;

// provider id -> model id -> model record
struct Catalog {
  std::map<std::string, std::map<std::string, schema::model::Info>> providers;
};

// OpenAI ChatGPT OAuth methods that receive the larger plan input caps.
bool signedInMethod(std::string_view methodID);

// Price tier input cap for metered GPT models from the listing's first price
// increase over its base price; absent when the model is not GPT or has no
// qualifying price tier.
std::optional<std::int64_t> standardInput(const schema::model::Info &model);

// Input cap for an OpenAI model under a ChatGPT plan. Models older than
// gpt-6.1 (and every Astra model) stay at 272k; newer models use 500k.
std::int64_t cap(const std::string &apiID);

// Applies the OpenAI context caps to existing catalog models, editing records
// in place. Non-OpenAI providers only receive price-derived caps; Codex direct
// API keys also receive caps for newer Sol and Terra models. Absent models are
// never recreated.
void applyPlugin(Catalog &catalog, bool signedIn);

}  // namespace lazycode::ai::provider_plugin::openai_context_caps
