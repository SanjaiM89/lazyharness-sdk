#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

TEST_CASE("skeleton builds and links", "[m0]") {
  nlohmann::json value = {{"ok", true}};
  REQUIRE(value["ok"].get<bool>());
}
