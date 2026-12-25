#pragma once

#include <map>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::ai::provider_plugin::neon {

using Json = lazycode::schema::Json;

struct Integration {
  std::string id;
  std::vector<Json> methods;

  bool operator==(const Integration &) const = default;
};

// The integration catalog the plugin transforms.
struct Catalog {
  std::map<std::string, Integration> integrations;
};

// Updates the neon integration's env credential method. models.dev also lists
// NEON_AI_GATEWAY_BASE_URL, which only fills the base URL template.
void applyIntegration(Catalog &catalog);

// Applies the Neon plugin's integration transform.
void applyPlugin(Catalog &catalog);

}  // namespace lazycode::ai::provider_plugin::neon
