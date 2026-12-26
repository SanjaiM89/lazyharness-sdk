#pragma once

#include <string>

#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// Azure OpenAI on a resource name or a custom base URL.
namespace lazycode::ai::providers::azure {

using Settings = provider::Settings;

lazycode::Result<provider::Factory, schema::AIError> declaration();
lazycode::Result<provider::Provider, schema::AIError> azure(const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> chatModel(const std::string &modelID,
                                                          const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> embeddingsModel(const std::string &modelID,
                                                                const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> messagesModel(const std::string &modelID,
                                                              const Settings &settings = {});

}  // namespace lazycode::ai::providers::azure
