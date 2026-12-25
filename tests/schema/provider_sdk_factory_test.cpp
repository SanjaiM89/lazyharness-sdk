#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>
#include <vector>

#include "schema/provider_sdk_factory.hpp"

using namespace lazycode::schema::provider_sdk_factory;

TEST_CASE("SDK factory installSpec selects the AI SDK v6 tag only for unversioned official packages", "[provider-sdk-factory]") {
  CHECK(installSpec("@ai-sdk/openai") == "@ai-sdk/openai@ai-v6");
  CHECK(installSpec("@ai-sdk/anthropic") == "@ai-sdk/anthropic@ai-v6");
  CHECK(installSpec("@ai-sdk/a") == "@ai-sdk/a@ai-v6");
  CHECK(installSpec("@ai-sdk/openai@7.0.0") == "@ai-sdk/openai@7.0.0");
  CHECK(installSpec("@ai-sdk/openai@ai-v6") == "@ai-sdk/openai@ai-v6");
  CHECK(installSpec("@ai-sdk/openai@latest") == "@ai-sdk/openai@latest");
  CHECK(installSpec("@ai-sdk/openai@^6") == "@ai-sdk/openai@^6");
  CHECK(installSpec("@ai-sdk/") == "@ai-sdk/");
  CHECK(installSpec("@ai-sdk/openai/openai") == "@ai-sdk/openai/openai");
  CHECK(installSpec("@ai-sdk/openai@beta/extra") == "@ai-sdk/openai@beta/extra");
  CHECK(installSpec("@scope/openai") == "@scope/openai");
  CHECK(installSpec("openai") == "openai");
  CHECK(installSpec("@ai-sdk") == "@ai-sdk");
  CHECK(installSpec("@ai-sdk/openai ") == "@ai-sdk/openai @ai-v6");
  CHECK(installSpec("file:///tmp/factory.js") == "file:///tmp/factory.js");
}

TEST_CASE("SDK factory loader installs, resolves, imports and picks the first create export", "[provider-sdk-factory]") {
  std::vector<std::string> calls;
  std::string addedSpec;
  std::string resolvedName;
  std::string resolvedDirectory;
  std::string importedPath;

  Loader loader;
  loader.add = [&](const std::string &spec) {
    calls.push_back("add");
    addedSpec = spec;
    return lazycode::Result<InstalledPackage, std::string>::ok(InstalledPackage{"@ai-sdk/openai", "/cache/openai"});
  };
  loader.resolveModule = [&](const std::string &name, const std::string &directory) {
    calls.push_back("resolve");
    resolvedName = name;
    resolvedDirectory = directory;
    return lazycode::Result<std::string, std::string>::ok("/cache/openai/index.js");
  };
  loader.importModule = [&](const std::string &path) {
    calls.push_back("import");
    importedPath = path;
    return lazycode::Result<ModuleExports, std::string>::ok(ModuleExports{
        {"helper", "not-a-factory"},
        {"createOpenAI", "first"},
        {"createSecond", "second"},
        {"xcreateThird", "third"},
    });
  };

  const auto loaded = loadSDKFactory(loader, "@ai-sdk/openai");
  REQUIRE(loaded);
  CHECK(loaded.value() == "first");
  CHECK(calls == std::vector<std::string>{"add", "resolve", "import"});
  CHECK(addedSpec == "@ai-sdk/openai@ai-v6");
  CHECK(resolvedName == "@ai-sdk/openai");
  CHECK(resolvedDirectory == "/cache/openai");
  CHECK(importedPath == "/cache/openai/index.js");

  calls.clear();
  const auto explicitVersion = loadSDKFactory(loader, "@ai-sdk/openai@6.0.0");
  REQUIRE(explicitVersion);
  CHECK(addedSpec == "@ai-sdk/openai@6.0.0");
  CHECK(calls == std::vector<std::string>{"add", "resolve", "import"});
}

TEST_CASE("SDK factory loader imports file URLs directly and reports missing exports or failures", "[provider-sdk-factory]") {
  int addCalls = 0;
  int resolveCalls = 0;
  std::string importedPath;
  ModuleExports exports{{"helper", "value"}};

  Loader loader;
  loader.add = [&](const std::string &) {
    ++addCalls;
    return lazycode::Result<InstalledPackage, std::string>::err("add should not run");
  };
  loader.resolveModule = [&](const std::string &, const std::string &) {
    ++resolveCalls;
    return lazycode::Result<std::string, std::string>::err("resolve should not run");
  };
  loader.importModule = [&](const std::string &path) {
    importedPath = path;
    return lazycode::Result<ModuleExports, std::string>::ok(exports);
  };

  const auto missing = loadSDKFactory(loader, "file:///tmp/factory.js");
  REQUIRE_FALSE(missing);
  CHECK(missing.error() == "Package file:///tmp/factory.js has no provider factory export");
  CHECK(addCalls == 0);
  CHECK(resolveCalls == 0);
  CHECK(importedPath == "file:///tmp/factory.js");

  exports = ModuleExports{{"createExact", Json::object()}};
  const auto direct = loadSDKFactory(loader, "file:///tmp/factory.js");
  REQUIRE(direct);
  CHECK(direct.value() == Json::object());

  exports = ModuleExports{{"create", "exact-prefix"}, {"createLater", "later"}};
  const auto exactPrefix = loadSDKFactory(loader, "file:///tmp/factory.js");
  REQUIRE(exactPrefix);
  CHECK(exactPrefix.value() == "exact-prefix");

  Loader addFailure = loader;
  addFailure.add = [&](const std::string &) {
    return lazycode::Result<InstalledPackage, std::string>::err("npm failed");
  };
  const auto failedAdd = loadSDKFactory(addFailure, "some-provider");
  REQUIRE_FALSE(failedAdd);
  CHECK(failedAdd.error() == "npm failed");

  Loader resolveFailure = loader;
  resolveFailure.add = [&](const std::string &) {
    return lazycode::Result<InstalledPackage, std::string>::ok(InstalledPackage{"some-provider", "/cache/pkg"});
  };
  resolveFailure.resolveModule = [&](const std::string &, const std::string &) {
    return lazycode::Result<std::string, std::string>::err("cannot resolve");
  };
  const auto failedResolve = loadSDKFactory(resolveFailure, "some-provider");
  REQUIRE_FALSE(failedResolve);
  CHECK(failedResolve.error() == "cannot resolve");

  Loader importFailure = loader;
  importFailure.importModule = [&](const std::string &) {
    return lazycode::Result<ModuleExports, std::string>::err("cannot import");
  };
  const auto failedImport = loadSDKFactory(importFailure, "file:///tmp/factory.js");
  REQUIRE_FALSE(failedImport);
  CHECK(failedImport.error() == "cannot import");
}
