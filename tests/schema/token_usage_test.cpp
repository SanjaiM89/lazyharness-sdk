#include <catch2/catch_test_macros.hpp>

#include "schema/token_usage.hpp"

using namespace lazycode::schema;

TEST_CASE("totals every token category", "[token-usage]") {
  REQUIRE(token_usage::total(token_usage::Info{
              .input = 1, .output = 2, .reasoning = 4, .cache = {.read = 8, .write = 16}}) == 31);
}

TEST_CASE("supports zero and large usage totals without rounding", "[token-usage]") {
  REQUIRE(token_usage::total(token_usage::Info{}) == 0);
  REQUIRE(token_usage::total(token_usage::Info{
              .input = 1'000'000'000,
              .output = 2'000'000'000,
              .reasoning = 3,
              .cache = {.read = 4'000'000'000, .write = 5}}) == 7'000'000'008);
}
