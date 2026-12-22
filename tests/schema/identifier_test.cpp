#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "schema/identifier.hpp"

using lazycode::schema::identifier::create;

TEST_CASE("keeps ascending order when one millisecond mints more than 4096 IDs", "[identifier]") {
  const int64_t timestamp = 1800000000000;
  std::vector<std::string> ids;
  for (int index = 0; index < 5000; index++) ids.push_back(create(false, timestamp).substr(0, 12));
  ids.push_back(create(false, timestamp + 1).substr(0, 12));
  ids.push_back(create(false, timestamp + 1).substr(0, 12));
  ids.push_back(create(false, timestamp + 2).substr(0, 12));
  std::vector<std::string> sorted = ids;
  std::sort(sorted.begin(), sorted.end());
  REQUIRE(std::set<std::string>(ids.begin(), ids.end()).size() == ids.size());
  REQUIRE(ids == sorted);
}

TEST_CASE("keeps descending order when one millisecond mints more than 4096 IDs", "[identifier]") {
  const int64_t timestamp = 1800000000010;
  std::vector<std::string> ids;
  for (int index = 0; index < 5000; index++) ids.push_back(create(true, timestamp).substr(0, 12));
  ids.push_back(create(true, timestamp + 1).substr(0, 12));
  ids.push_back(create(true, timestamp + 1).substr(0, 12));
  ids.push_back(create(true, timestamp + 2).substr(0, 12));
  std::vector<std::string> sorted = ids;
  std::sort(sorted.begin(), sorted.end());
  std::reverse(sorted.begin(), sorted.end());
  REQUIRE(std::set<std::string>(ids.begin(), ids.end()).size() == ids.size());
  REQUIRE(ids == sorted);
}

TEST_CASE("encodes an explicit earlier timestamp as that timestamp", "[identifier]") {
  create(false, 1900000000000);
  const uint64_t expected = 1000ull * 0x1000ull + 1ull;
  constexpr char hex[] = "0123456789abcdef";
  std::string rendered;
  for (int shift = 44; shift >= 0; shift -= 4) rendered.push_back(hex[(expected >> shift) & 0xf]);
  REQUIRE(create(false, 1000).substr(0, 12) == rendered);
}
