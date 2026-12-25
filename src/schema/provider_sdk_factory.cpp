#include "schema/provider_sdk_factory.hpp"

namespace lazycode::schema::provider_sdk_factory {

namespace {
constexpr std::string_view OFFICIAL_PREFIX = "@ai-sdk/";
}

std::string installSpec(std::string_view packageName) {
  if (!packageName.starts_with(OFFICIAL_PREFIX)) return std::string(packageName);
  const std::string_view rest = packageName.substr(OFFICIAL_PREFIX.size());
  if (rest.empty() || rest.find_first_of("/@") != std::string_view::npos) return std::string(packageName);
  return std::string(packageName) + "@ai-v6";
}

Result<Json, std::string> loadSDKFactory(const Loader &loader, std::string_view packageName) {
  using Loaded = Result<Json, std::string>;
  std::string installedPath;
  if (packageName.starts_with("file://")) {
    installedPath = std::string(packageName);
  } else {
    const auto installed = loader.add(installSpec(packageName));
    if (!installed) return Loaded::err(installed.error());
    const auto resolved = loader.resolveModule(installed.value().name, installed.value().directory);
    if (!resolved) return Loaded::err(resolved.error());
    installedPath = resolved.value();
  }

  const auto imported = loader.importModule(installedPath);
  if (!imported) return Loaded::err(imported.error());
  for (const auto &[name, value] : imported.value()) {
    if (name.starts_with("create")) return Loaded::ok(value);
  }
  return Loaded::err("Package " + std::string(packageName) + " has no provider factory export");
}

}  // namespace lazycode::schema::provider_sdk_factory
