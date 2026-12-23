#include <catch2/catch_test_macros.hpp>

#include <string>

#include "ai/protocols/utils/mistral_tool_id.hpp"

using namespace lazycode::ai::protocols::utils::mistral_tool_id;

TEST_CASE("mistral tool ids are nine alphanumerics", "[ai-mistral-tool-id]") {
  REQUIRE(valid("abc123XYZ"));
  REQUIRE(!valid("abc123XY"));
  REQUIRE(!valid("abc123XY!"));
  REQUIRE(!valid(""));

  const std::string hashed = hash("call_abc");
  REQUIRE(hashed.size() == 9);
  REQUIRE(valid(hashed));
  REQUIRE(hash("call_abc") == hashed);
  REQUIRE(hash("call_abd") != hashed);
}

TEST_CASE("mistral id normalization keeps valid ids and reserves them", "[ai-mistral-tool-id]") {
  const auto normalize = idNormalizer({"abc123XYZ", "bad id", "bad id", "other!"});
  REQUIRE(normalize("abc123XYZ") == "abc123XYZ");

  const std::string first = normalize("bad id");
  REQUIRE(valid(first));
  REQUIRE(first != "abc123XYZ");
  REQUIRE(normalize("bad id") == first);
  REQUIRE(normalize("other!") != first);

  // A hash that collides with a valid history id is rehashed.
  const std::string taken = hash("x");
  const auto colliding = idNormalizer({taken});
  REQUIRE(colliding("x") != taken);
  REQUIRE(colliding("x") == hash("x:1"));
}
