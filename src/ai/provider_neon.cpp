#include "ai/provider_neon.hpp"

#include <algorithm>

namespace lazycode::ai::provider_plugin::neon {

void applyIntegration(Catalog &catalog) {
  auto &integration = catalog.integrations["neon"];
  integration.id = "neon";
  const Json method = Json{{"type", "env"}, {"names", Json::array({"NEON_AI_GATEWAY_TOKEN"})}};
  const auto existing = std::find_if(integration.methods.begin(), integration.methods.end(),
                                     [](const Json &candidate) {
                                       return candidate.is_object() && candidate.value("type", "") == "env";
                                     });
  if (existing == integration.methods.end())
    integration.methods.push_back(method);
  else
    *existing = method;
}

void applyPlugin(Catalog &catalog) { applyIntegration(catalog); }

}  // namespace lazycode::ai::provider_plugin::neon
