#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

#include "util/runtime_import.hpp"

namespace fs = std::filesystem;
using lazycode::util::runtime_import::importModule;
using lazycode::util::runtime_import::resolveModule;

TEST_CASE("resolves and loads a shared module", "[runtime-import]") {
  const fs::path fixture = RUNTIME_IMPORT_FIXTURE;
  const auto resolved = resolveModule(fixture.filename().string(), fixture.parent_path().string());
  REQUIRE(resolved.hasValue());
  REQUIRE(resolved.value() == fs::weakly_canonical(fixture).string());

  auto module = importModule(resolved.value());
  REQUIRE(module.hasValue());
  void *symbol = module->symbol("fixture_value");
  REQUIRE(symbol != nullptr);
  using Value = int (*)();
  REQUIRE(reinterpret_cast<Value>(symbol)() == 42);
}

TEST_CASE("resolves relative module paths", "[runtime-import]") {
  const fs::path fixture = RUNTIME_IMPORT_FIXTURE;
  const std::string relative = "./" + fixture.filename().string();
  const auto resolved = resolveModule(relative, fixture.parent_path().string());
  REQUIRE(resolved.hasValue());
  REQUIRE(resolved.value() == fs::weakly_canonical(fixture).string());
}

TEST_CASE("reports unresolved modules", "[runtime-import]") {
  const auto missing = resolveModule("no-such-module-xyz", "/tmp");
  REQUIRE_FALSE(missing.hasValue());
  REQUIRE(missing.error().find("no-such-module-xyz") != std::string::npos);

  const auto failed = importModule("/tmp/no-such-module-xyz.so");
  REQUIRE_FALSE(failed.hasValue());
}
