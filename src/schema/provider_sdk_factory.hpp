#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::schema::provider_sdk_factory {

using Json = lazycode::schema::Json;

struct InstalledPackage {
  std::string name;
  std::string directory;
};

using ModuleExports = std::vector<std::pair<std::string, Json>>;

// File and package operations the loader needs. Runtime wiring supplies npm,
// module resolution/dynamic import, and JS module exports; tests or the port
// can substitute any implementation.
struct Loader {
  std::function<Result<InstalledPackage, std::string>(const std::string &)> add;
  std::function<Result<std::string, std::string>(const std::string &, const std::string &)> resolveModule;
  std::function<Result<ModuleExports, std::string>(const std::string &)> importModule;
};

// Official unversioned @ai-sdk/* packages install the AI SDK v6 dist-tag.
// Explicit versions, ranges, tags, scoped non-official packages and names with
// extra path segments are left unchanged.
std::string installSpec(std::string_view packageName);

// Installs (unless packageName is a file:// URL), resolves, imports, and picks
// the first module export whose name starts with "create".
Result<Json, std::string> loadSDKFactory(const Loader &loader, std::string_view packageName);

}  // namespace lazycode::schema::provider_sdk_factory
