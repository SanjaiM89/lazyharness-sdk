#include <catch2/catch_test_macros.hpp>

#include "schema/filesystem.hpp"

using namespace lazycode::schema;

TEST_CASE("moved class schemas remain constructible", "[compatibility]") {
  const filesystem::FindInput input{.query = "src"};
  REQUIRE(input.query == "src");
}
