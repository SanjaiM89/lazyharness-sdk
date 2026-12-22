#include <catch2/catch_test_macros.hpp>

#include <string>

#include "schema/workspace_id.hpp"

using namespace lazycode::schema::workspace_id;

TEST_CASE("accepts well-formed wrk_ identifiers", "[workspace-id]") {
  REQUIRE(isValid(create()));
  REQUIRE(isValid("wrk_abc123"));
  REQUIRE(isValid("wrk_01Test-Upper_Case"));
}

TEST_CASE("rejects malformed wrk prefixes that would slip past idle tracking", "[workspace-id]") {
  for (const char *invalid : {"wrk", "wrk_", "wrk_a.b", "wrk_a/b", "wrk_a:b", "wrk a", "local", "gpu"}) {
    REQUIRE_FALSE(isValid(invalid));
    REQUIRE_FALSE(decode(invalid).has_value());
  }
}
