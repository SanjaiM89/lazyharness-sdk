#pragma once

#include <string>

#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// Fireworks' native Chat Completions and Embeddings host.
namespace lazycode::ai::providers::fireworks {

using Settings = provider::Settings;

lazycode::Result<provider::Factory, schema::AIError> declaration();
lazycode::Result<provider::Provider, schema::AIError> fireworks(const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> embeddingsModel(const std::string &modelID,
                                                                 const Settings &settings = {});

}  // namespace lazycode::ai::providers::fireworks
