#include <catch2/catch_test_macros.hpp>

#include "schema/model.hpp"

TEST_CASE("parses model references at the first slash", "[model-parse]") {
  REQUIRE(lazycode::schema::model::parse("vendor/model") ==
          lazycode::schema::model::Parsed{"vendor", "model"});
  REQUIRE(lazycode::schema::model::parse("vendor/team/model") ==
          lazycode::schema::model::Parsed{"vendor", "team/model"});
  REQUIRE(lazycode::schema::model::parse("vendor") == lazycode::schema::model::Parsed{"vendor", ""});
}
