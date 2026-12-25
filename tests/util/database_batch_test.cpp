#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "util/database_batch.hpp"

using lazycode::util::database_batch::batches;
using lazycode::util::database_batch::insertBatches;

TEST_CASE("splits items under the bound parameter limit", "[database-batch]") {
  std::vector<int> items;
  for (int i = 0; i < 205; ++i) items.push_back(i);
  const auto result = batches(items, 2);
  REQUIRE(result.size() == 5);
  REQUIRE(result[0].size() == 50);
  REQUIRE(result[0].front() == 0);
  REQUIRE(result[0].back() == 49);
  REQUIRE(result[4].size() == 5);
  REQUIRE(result[4].front() == 200);
  REQUIRE(result[4].back() == 204);
}

TEST_CASE("accounts for fixed parameters and rounds down to at least one", "[database-batch]") {
  std::vector<int> items{1, 2, 3, 4, 5};
  const auto withFixed = batches(items, 10, 50);
  REQUIRE(withFixed.size() == 1);
  REQUIRE(withFixed[0].size() == 5);
  const auto tight = batches(items, 60, 50);
  REQUIRE(tight.size() == 5);
  REQUIRE(tight[0] == std::vector<int>{1});
  REQUIRE(tight[4] == std::vector<int>{5});
}

TEST_CASE("batches multi-row inserts by column count", "[database-batch]") {
  std::vector<std::string> rows;
  for (int i = 0; i < 12; ++i) rows.push_back("row" + std::to_string(i));
  const auto result = insertBatches(rows, 30);
  REQUIRE(result.size() == 4);
  REQUIRE(result[0].size() == 3);
  REQUIRE(result[3] == std::vector<std::string>{"row9", "row10", "row11"});
  REQUIRE(batches(std::vector<int>{}, 1).empty());
}
