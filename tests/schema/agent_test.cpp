#include <catch2/catch_test_macros.hpp>

#include <string>

#include "schema/agent.hpp"
#include "schema/permission.hpp"

TEST_CASE("Agent.Color preserves configured colors at the public boundary", "[agent]") {
  const auto encode = [](const std::string &color) {
    lazycode::schema::agent::Info info = lazycode::schema::agent::defaultInfo("build");
    info.color = color;
    const lazycode::schema::Json encoded = lazycode::schema::encode(info);
    return encoded.at("color").get<std::string>();
  };

  REQUIRE(encode("info") == "info");
  REQUIRE(encode("custom-color") == "custom-color");
}

TEST_CASE("Agent.Info.default builds the permissive primary agent", "[agent]") {
  const lazycode::schema::agent::Info info = lazycode::schema::agent::defaultInfo("build");
  REQUIRE(info.name == "build");
  REQUIRE(info.mode == lazycode::schema::agent::Mode::primary);
  REQUIRE_FALSE(info.hidden);
  REQUIRE(info.permissions.size() == 4);
  REQUIRE(info.permissions[0].effect == lazycode::schema::permission::Effect::allow);
  REQUIRE(info.permissions[1].resource == "*.env");
  REQUIRE(info.permissions[1].effect == lazycode::schema::permission::Effect::ask);

  const lazycode::schema::Json encoded = lazycode::schema::encode(info);
  const auto decoded = lazycode::schema::decode<lazycode::schema::agent::Info>(encoded);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == info);
}

TEST_CASE("Agent.Info rejects non-positive step allowances", "[agent]") {
  lazycode::schema::Json encoded = lazycode::schema::encode(lazycode::schema::agent::defaultInfo("build"));
  encoded["steps"] = 0;
  REQUIRE_FALSE(lazycode::schema::decode<lazycode::schema::agent::Info>(encoded).hasValue());
  encoded["steps"] = 3;
  REQUIRE(lazycode::schema::decode<lazycode::schema::agent::Info>(encoded).hasValue());
}
