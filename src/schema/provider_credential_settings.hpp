#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/credential.hpp"

namespace lazycode::schema::provider_credential_settings {

// Picks the listed metadata entries a provider package accepts as settings.
// Only non-empty string values are taken; other metadata keys and values are
// ignored.
std::map<std::string, std::string> metadataSettings(const std::optional<credential::Metadata> &metadata,
                                                    const std::vector<std::string> &keys);

}  // namespace lazycode::schema::provider_credential_settings
