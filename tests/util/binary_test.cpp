#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "util/binary.hpp"

namespace {

struct Item {
  std::string id;
};

}  // namespace

TEST_CASE("finds sorted values and their insertion points", "[binary]") {
  const std::vector<Item> values{{"a"}, {"c"}, {"e"}};
  const auto compare = [](const Item &item) { return item.id; };
  const auto found = lazycode::util::binary::search(values, "c", compare);
  REQUIRE(found.found);
  REQUIRE(found.index == 1);
  const auto missing = lazycode::util::binary::search(values, "d", compare);
  REQUIRE_FALSE(missing.found);
  REQUIRE(missing.index == 2);
  const auto before = lazycode::util::binary::search(values, "0", compare);
  REQUIRE_FALSE(before.found);
  REQUIRE(before.index == 0);
}

TEST_CASE("inserts before the first matching sorted value", "[binary]") {
  std::vector<Item> values{{"a"}, {"c"}, {"c"}, {"e"}};
  const Item item{"c"};
  const auto compare = [](const Item &value) { return value.id; };
  lazycode::util::binary::insert(values, item, compare);
  REQUIRE(values.size() == 5);
  REQUIRE(values[0].id == "a");
  REQUIRE(values[1].id == "c");
  REQUIRE(values[2].id == "c");
  REQUIRE(values[3].id == "c");
  REQUIRE(values[4].id == "e");
}
