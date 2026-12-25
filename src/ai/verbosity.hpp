#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"
#include "schema/model.hpp"

namespace lazycode::ai::verbosity {

// Whether the OpenAI model ID is known to accept the Responses textVerbosity option.
bool supportsVerbosity(std::string_view id);

// Maps a model ID through the provider package that owns the request; returns
// nullopt for packages that do not expose an OpenAI model ID.
std::optional<std::string> openAIModelID(const schema::model::Info &model);

// Applies the plugin's request hook to a resolved model snapshot. Leaves
// options untouched when textVerbosity is already present, the model is
// unknown to the rule, or the model/variant already configures it. Returns
// whether options was changed.
bool applyHook(const schema::model::Info &model,
               const std::optional<schema::model::VariantID> &variant,
               schema::Json &options);

}  // namespace lazycode::ai::verbosity
