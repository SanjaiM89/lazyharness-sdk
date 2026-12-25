#pragma once

#include <map>
#include <optional>
#include <string>

#include "schema/provider.hpp"

namespace lazycode::ai::model_inherit {

// Wire-protocol transcription specifiers that map to a generic provider
// entrypoint.
const std::map<std::string, std::string> &transcriptionEntrypoints();

// Provider settings inherited by a model. Bedrock aliases switching packages
// drop legacy AWS settings so the target provider does not receive them;
// explicit model and variant overlays still win later.
std::optional<schema::provider::Settings> inheritedSettings(
    const std::optional<schema::provider::Info> &provider,
    const std::optional<std::string> &specifier);

}  // namespace lazycode::ai::model_inherit
