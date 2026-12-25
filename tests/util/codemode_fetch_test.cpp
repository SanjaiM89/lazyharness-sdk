#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>
#include <string>

#include "util/codemode_fetch.hpp"

using nlohmann::json;
using lazycode::util::codemode_fetch::display;
using lazycode::util::codemode_fetch::idempotent;

TEST_CASE("retries only a GET or HEAD", "[codemode-fetch]") {
  REQUIRE(idempotent(json::object()));
  REQUIRE(idempotent(json::object()));
  REQUIRE(idempotent(json({{"method", "get"}})));
  REQUIRE(idempotent(json({{"method", "HEAD"}})));
  REQUIRE_FALSE(idempotent(json({{"method", "post"}})));
  REQUIRE_FALSE(idempotent(json({{"method", "DELETE"}})));
}

TEST_CASE("does not retry a method that is not a string", "[codemode-fetch]") {
  REQUIRE_FALSE(idempotent(json({{"method", 200}})));
  REQUIRE_FALSE(idempotent(json({{"method", nullptr}})));
  REQUIRE_FALSE(idempotent(json({{"method", json::object()}})));
}

TEST_CASE("displays the fetch method and URL", "[codemode-fetch]") {
  REQUIRE(display(json("https://example.com/"), json::object()) ==
          lazycode::util::codemode_fetch::Display{"GET", "https://example.com/"});
  REQUIRE(display(json("https://example.com/"), json({{"method", "post"}})) ==
          lazycode::util::codemode_fetch::Display{"POST", "https://example.com/"});
  REQUIRE(display(json("https://example.com/"), json({{"method", nullptr}})) ==
          lazycode::util::codemode_fetch::Display{"NULL", "https://example.com/"});
}
