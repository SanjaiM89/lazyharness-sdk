#pragma once

#include <string>

#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// A host that serves the Anthropic Messages API at `baseURL`, authenticated by
// an `x-api-key` or a bearer token.
namespace lazycode::ai::providers::anthropic_compatible {

using Settings = provider::Settings;

lazycode::Result<provider::Factory, schema::AIError> declaration();
lazycode::Result<provider::Provider, schema::AIError> anthropicCompatible(const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings = {});

}  // namespace lazycode::ai::providers::anthropic_compatible
