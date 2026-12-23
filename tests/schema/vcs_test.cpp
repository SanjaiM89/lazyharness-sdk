#include <catch2/catch_test_macros.hpp>

#include "schema/vcs.hpp"

using namespace lazycode::schema;

TEST_CASE("review base preserves its stable identity and local provenance", "[vcs]") {
  const Json base = {{"name", "release"}, {"ref", "refs/heads/release"}};
  for (const char *source : {"reflog", "default"}) {
    Json input = base;
    input["source"] = source;
    const auto decoded = decode<vcs::Base>(input);
    REQUIRE(decoded.hasValue());
    Json expected = base;
    expected["source"] = source;
    REQUIRE(encode(decoded.value()) == expected);
  }
  Json configured = base;
  configured["source"] = "configured";
  REQUIRE_FALSE(decode<vcs::Base>(configured).hasValue());
  Json worktree = base;
  worktree["source"] = "worktree";
  REQUIRE_FALSE(decode<vcs::Base>(worktree).hasValue());
}

TEST_CASE("review modes preserve shipped working and combined branch names", "[vcs]") {
  for (const char *mode : {"working", "branch", "committed"}) {
    const auto decoded = decode<vcs::Mode>(mode);
    REQUIRE(decoded.hasValue());
    REQUIRE(encode(decoded.value()) == mode);
  }
  REQUIRE_FALSE(decode<vcs::Mode>("unknown").hasValue());
}
