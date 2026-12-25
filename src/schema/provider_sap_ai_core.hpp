#pragma once

#include <optional>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::provider_sap_ai_core {

struct ResolvedServiceKey {
  // Effective AICORE_SERVICE_KEY used for truthiness when building SDK options.
  std::optional<std::string> serviceKey;
  // Value to write into AICORE_SERVICE_KEY when it is not already truthy.
  std::optional<std::string> envAssignment;

  bool operator==(const ResolvedServiceKey &) const = default;
};

// Environment key takes precedence via nullish coalescing (an empty
// environment string still shadows the option); only a truthy resolved key
// writes back a missing/falsy environment entry.
ResolvedServiceKey resolveServiceKey(const std::optional<std::string> &envServiceKey, const Json &options);

// Empty object when no truthy service key, otherwise the deployment metadata
// options passed to the provider factory. Absent environment values are
// omitted from the JSON object.
Json factoryOptions(const ResolvedServiceKey &resolved, const std::optional<std::string> &deploymentId,
                    const std::optional<std::string> &resourceGroup);

}  // namespace lazycode::schema::provider_sap_ai_core
