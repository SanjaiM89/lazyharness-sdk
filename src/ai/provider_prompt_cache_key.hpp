#pragma once

#include <map>
#include <string>
#include <vector>

#include "schema/provider.hpp"

// Chat-completions `prompt_cache_key` body support for catalog providers
// without a dedicated AI package. Only unscoped body-key support is listed;
// scoped-only support is left off because the boolean cannot express route
// scope.
namespace lazycode::ai::provider_plugin::prompt_cache_key {

const std::vector<std::string> &providerIDs();

// Sets supportsPromptCacheKey on an existing provider, preserving its other
// compatibility settings.
void apply(lazycode::schema::provider::Info &provider);

// Applies the transform to every listed provider present in the catalog.
void applyPlugin(std::map<std::string, lazycode::schema::provider::Info> &providers);

}  // namespace lazycode::ai::provider_plugin::prompt_cache_key
