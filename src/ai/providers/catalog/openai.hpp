#pragma once

#include "schema/codec.hpp"

namespace lazycode::ai::providers::catalog {

// Bundled OpenAI model catalog, keyed by API and model ID.
const lazycode::schema::Json &openai();

}  // namespace lazycode::ai::providers::catalog
