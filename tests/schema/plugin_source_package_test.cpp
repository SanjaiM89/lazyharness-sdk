#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "schema/plugin_source_package.hpp"

namespace {

using lazycode::schema::plugin::source_package::Exists;
using lazycode::schema::plugin::source_package::missingPackageTarget;

Exists existingManifests(std::set<std::string> manifests, std::vector<std::string> *checked = nullptr) {
  return [manifests = std::move(manifests), checked](const std::string &path) {
    if (checked != nullptr) checked->push_back(path);
    return manifests.contains(path);
  };
}

}  // namespace

TEST_CASE("missing package target skips package-internal imports", "[schema][plugin-source-package]") {
  std::vector<std::string> checked;
  const Exists exists = existingManifests({"/repo/package.json"}, &checked);
  CHECK_FALSE(missingPackageTarget("#internal", "/repo/src/index.ts", exists).has_value());
  CHECK_FALSE(missingPackageTarget("#internal/subpath", "/repo/src/index.ts", exists).has_value());
  CHECK(checked.empty());
}

TEST_CASE("missing package target finds the nearest package manifest for scoped and unscoped packages",
          "[schema][plugin-source-package]") {
  const Exists exists = existingManifests({
      "/repo/packages/app/package.json",
      "/repo/package.json",
  });

  std::vector<std::string> checked;
  const Exists recording = existingManifests({
                                           "/repo/packages/app/package.json",
                                           "/repo/package.json",
                                       },
                                       &checked);
  CHECK(missingPackageTarget("@scope/pkg/subpath", "/repo/packages/app/src/index.ts", recording) ==
        std::optional<std::string>("/repo/packages/app/node_modules/@scope/pkg"));
  REQUIRE(checked.size() == 2);
  CHECK(checked[0] == "/repo/packages/app/src/package.json");
  CHECK(checked[1] == "/repo/packages/app/package.json");

  CHECK(missingPackageTarget("plain/subpath", "/repo/packages/app/src/index.ts", exists) ==
        std::optional<std::string>("/repo/packages/app/node_modules/plain"));

  const Exists rootOnly = existingManifests({"/repo/package.json"});
  CHECK(missingPackageTarget("@scope/pkg", "/repo/packages/app/src/index.ts", rootOnly) ==
        std::optional<std::string>("/repo/node_modules/@scope/pkg"));
}

TEST_CASE("missing package target falls back to the importer directory without a manifest",
          "[schema][plugin-source-package]") {
  std::vector<std::string> checked;
  const Exists none = [&](const std::string &path) {
    checked.push_back(path);
    return false;
  };
  CHECK(missingPackageTarget("pkg/sub", "/repo/packages/app/src/index.ts", none) ==
        std::optional<std::string>("/repo/packages/app/src/node_modules/pkg"));
  REQUIRE_FALSE(checked.empty());
  CHECK(checked.back() == "/package.json");
  CHECK(checked.front() == "/repo/packages/app/src/package.json");
}

TEST_CASE("missing package target handles relative importers and empty or malformed specifiers",
          "[schema][plugin-source-package]") {
  const Exists exists = existingManifests({"/a/package.json"});

  CHECK(missingPackageTarget("pkg", "/a/src/index.ts", exists) ==
        std::optional<std::string>("/a/node_modules/pkg"));
  CHECK(missingPackageTarget("@scope", "/a/src/index.ts", exists) ==
        std::optional<std::string>("/a/node_modules/@scope"));
  CHECK(missingPackageTarget("pkg", "a/b.js", existingManifests({"a/package.json"})) ==
        std::optional<std::string>("a/node_modules/pkg"));
  CHECK(missingPackageTarget("", "/a/src/index.ts", exists) ==
        std::optional<std::string>("/a/node_modules"));
  CHECK(missingPackageTarget("/leading", "/a/src/index.ts", exists) ==
        std::optional<std::string>("/a/node_modules"));
}
