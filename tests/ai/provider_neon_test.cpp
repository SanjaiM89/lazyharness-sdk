#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "ai/provider_neon.hpp"

using namespace lazycode::ai::provider_plugin::neon;

TEST_CASE("neon integration updates its env credential method") {
  Catalog catalog;
  catalog.integrations["neon"] = Integration{
      .id = "neon",
      .methods = {Json{{"type", "env"}, {"names", Json::array({"OTHER_TOKEN"})}},
                  Json{{"type", "oauth"}, {"id", "neon"}}},
  };
  catalog.integrations["other"] = Integration{
      .id = "other",
      .methods = {Json{{"type", "env"}, {"names", Json::array({"OTHER"})}}},
  };

  applyPlugin(catalog);

  const auto &neon = catalog.integrations.at("neon");
  REQUIRE(neon.methods.size() == 2);
  CHECK(neon.methods[0] == Json{{"type", "env"}, {"names", Json::array({"NEON_AI_GATEWAY_TOKEN"})}});
  // Non-env methods are left untouched.
  CHECK(neon.methods[1] == Json{{"type", "oauth"}, {"id", "neon"}});
  CHECK(catalog.integrations.at("other").methods[0]["names"] == Json::array({"OTHER"}));
}

TEST_CASE("neon integration adds an env method when none exists") {
  Catalog catalog;
  catalog.integrations["neon"] = Integration{.id = "neon", .methods = {Json{{"type", "oauth"}}}};

  applyPlugin(catalog);

  const auto &neon = catalog.integrations.at("neon");
  REQUIRE(neon.methods.size() == 2);
  CHECK(neon.methods[1] == Json{{"type", "env"}, {"names", Json::array({"NEON_AI_GATEWAY_TOKEN"})}});
}

TEST_CASE("neon integration is created when missing") {
  Catalog catalog;
  applyPlugin(catalog);
  const auto &neon = catalog.integrations.at("neon");
  CHECK(neon.id == "neon");
  REQUIRE(neon.methods.size() == 1);
  CHECK(neon.methods[0] == Json{{"type", "env"}, {"names", Json::array({"NEON_AI_GATEWAY_TOKEN"})}});
}
