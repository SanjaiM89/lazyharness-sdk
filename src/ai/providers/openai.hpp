#pragma once

#include <optional>
#include <string>

#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// OpenAI's hosted API.
namespace lazycode::ai::providers::openai {

using Settings = provider::Settings;

lazycode::Result<provider::Factory, schema::AIError> declaration();
lazycode::Result<provider::Provider, schema::AIError> openai(const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> chatModel(const std::string &modelID,
                                                          const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> embeddingsModel(const std::string &modelID,
                                                                const Settings &settings = {});

}  // namespace lazycode::ai::providers::openai
