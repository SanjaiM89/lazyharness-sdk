#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

#include "util/slug.hpp"

TEST_CASE("creates adjective-noun slugs from the fixed word lists", "[slug]") {
  using namespace lazycode::util::slug;
  REQUIRE(adjectives().size() == 29);
  REQUIRE(nouns().size() == 31);
  for (int i = 0; i < 50; ++i) {
    const auto value = create();
    const auto dash = value.find('-');
    REQUIRE(dash != std::string::npos);
    const std::string adj = value.substr(0, dash);
    const std::string noun = value.substr(dash + 1);
    REQUIRE(std::find(adjectives().begin(), adjectives().end(), adj) != adjectives().end());
    REQUIRE(std::find(nouns().begin(), nouns().end(), noun) != nouns().end());
  }
}
