#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>

#include "util/app.hpp"
#include "util/layer_node.hpp"

TEST_CASE("formats app metadata as a user agent", "[app]") {
  const auto info = lazycode::util::app::make(
      {std::optional<std::string>("sdk"), std::optional<std::string>("1.2.3"), std::optional<std::string>("beta")});
  REQUIRE(lazycode::util::app::useragent(info) == "opencode/beta/1.2.3/sdk");
  REQUIRE(lazycode::util::app::make() == lazycode::util::app::Info{"opencode", "unknown", "unknown"});

  lazycode::util::layer_node::Context context;
  lazycode::util::app::layer({.name = "sdk"}).build(context);
  REQUIRE(context.get<lazycode::util::app::Info>() != nullptr);
  REQUIRE(context.get<lazycode::util::app::Info>()->name == "sdk");
  REQUIRE(context.get<lazycode::util::app::Info>()->version == "unknown");
  REQUIRE(lazycode::util::app::node().isNode);
}
