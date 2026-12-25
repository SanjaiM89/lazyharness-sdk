#include "schema/provider_sap_ai_core.hpp"

namespace lazycode::schema::provider_sap_ai_core {

namespace {

bool truthy(const std::optional<std::string> &value) { return value && !value->empty(); }

std::optional<std::string> optionServiceKey(const Json &options) {
  if (!options.is_object()) return std::nullopt;
  const auto found = options.find("serviceKey");
  if (found == options.end() || !found->is_string()) return std::nullopt;
  return found->get<std::string>();
}

}  // namespace

ResolvedServiceKey resolveServiceKey(const std::optional<std::string> &envServiceKey, const Json &options) {
  ResolvedServiceKey out;
  out.serviceKey = envServiceKey ? envServiceKey : optionServiceKey(options);
  if (truthy(out.serviceKey) && !truthy(envServiceKey)) out.envAssignment = out.serviceKey;
  return out;
}

Json factoryOptions(const ResolvedServiceKey &resolved, const std::optional<std::string> &deploymentId,
                    const std::optional<std::string> &resourceGroup) {
  Json out = Json::object();
  if (!truthy(resolved.serviceKey)) return out;
  if (deploymentId) out["deploymentId"] = *deploymentId;
  if (resourceGroup) out["resourceGroup"] = *resourceGroup;
  return out;
}

}  // namespace lazycode::schema::provider_sap_ai_core
