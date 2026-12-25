#include <catch2/catch_test_macros.hpp>

#include "util/environment_host.hpp"

using namespace lazycode::util::environment_host;

TEST_CASE("EnvironmentHost unavailable spawner fails with a typed location error", "[environment-host]") {
  const SpawnError error = unavailableSpawner().spawn();
  REQUIRE(error.tag == "PlatformError");
  REQUIRE(error.module == "Environment");
  REQUIRE(error.method == "spawn");
  REQUIRE(error.message().find("location has no execution plane") != std::string::npos);
}

TEST_CASE("EnvironmentHost layers expose local execution availability", "[environment-host]") {
  REQUIRE(unavailableLayer() == Interface{.available = false});
  REQUIRE(node().isNode);
}
