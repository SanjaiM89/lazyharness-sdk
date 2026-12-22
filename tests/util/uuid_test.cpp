#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string>

#include "util/uuid.hpp"

using lazycode::util::UuidSource;
using lazycode::util::uuid;

TEST_CASE("uses randomUUID in secure contexts", "[uuid]") {
  UuidSource source{[] { return std::string("00000000-0000-0000-0000-000000000000"); }, true, [] { return 0.5; }};
  REQUIRE(uuid(source) == "00000000-0000-0000-0000-000000000000");
}

TEST_CASE("falls back when randomUUID is unusable", "[uuid]") {
  const auto random = [] { return 0.5; };

  SECTION("in insecure contexts") {
    UuidSource source{[] { return std::string("00000000-0000-0000-0000-000000000000"); }, false, random};
    REQUIRE(uuid(source) == "8");
  }

  SECTION("when randomUUID throws") {
    UuidSource source{
        []() -> std::string { throw std::runtime_error("Failed"); }, true, random};
    REQUIRE(uuid(source) == "8");
  }

  SECTION("when randomUUID is unavailable") {
    UuidSource source{nullptr, true, random};
    REQUIRE(uuid(source) == "8");
  }
}
