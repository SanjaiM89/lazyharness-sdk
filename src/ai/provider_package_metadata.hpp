#pragma once

#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace lazycode::ai::provider_package_metadata {

struct PackageInfo {
  std::string provider;
  std::string api;
  std::string auth;

  bool operator==(const PackageInfo &) const = default;
};

// Normalizes a provider package specifier: legacy @opencode-ai/ai scope paths
// map to @opencode/ai, and a leading `aisdk:` prefix is stripped.
std::string packageName(std::string_view value);

// Legacy entrypoint aliases kept for persisted configs.
const std::set<std::string> &aliases();
// Every known package specifier, including aliases.
const std::set<std::string> &all();

// Metadata for an exact bundled package specifier (aliases included).
std::optional<PackageInfo> get(std::string_view specifier);

// True when an enabled keyless provider should receive `apiKey: false`.
bool usesApiKeyAuth(const std::optional<std::string> &specifier);

// Credential setting key that receives an OAuth token.
std::string oauthTokenKey(std::string_view specifier);

}  // namespace lazycode::ai::provider_package_metadata
