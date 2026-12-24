#pragma once

#include <string>

#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// Cerebras's native Chat Completions host.
namespace lazycode::ai::providers::cerebras {

using Settings = provider::Settings;

lazycode::Result<provider::Factory, schema::AIError> declaration();
lazycode::Result<provider::Provider, schema::AIError> cerebras(const Settings &settings = {});
lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings = {});

}  // namespace lazycode::ai::providers::cerebras
