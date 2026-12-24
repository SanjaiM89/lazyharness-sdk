#pragma once

#include <string>

#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// Cohere's provider: the native v2 Chat API, plus its OpenAI-compatible chat
// and embeddings endpoints.
namespace lazycode::ai::providers::cohere {

using Settings = provider::Settings;

lazycode::Result<provider::Factory, schema::AIError> declaration();
lazycode::Result<provider::Provider, schema::AIError> cohere(const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> chatModel(const std::string &modelID,
                                                          const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> embeddingsModel(const std::string &modelID,
                                                                const Settings &settings = {});

}  // namespace lazycode::ai::providers::cohere
