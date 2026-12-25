#include <catch2/catch_test_macros.hpp>

#include "simulation/backend/network.hpp"
#include "support/awaitable.hpp"

using namespace lazycode;
using namespace lazycode::simulation::network;

TEST_CASE("keeps routes and request logs local to each network", "[simulation-network]") {
  const auto clock = [] { return 1234.0; };
  Run first({json("GET", "https://example.test/value", schema::Json{{"source", "first"}})}, clock);
  Run second({}, clock);
  const Request request{"GET", "https://example.test/value", {}, std::nullopt};

  const auto response = runAwaitable(first.execute(request));
  REQUIRE(response.hasValue());
  REQUIRE(response->body == "{\"source\":\"first\"}");
  REQUIRE(response->status == 200);
  REQUIRE(response->headers.at("content-type") == "application/json");

  const auto denied = runAwaitable(second.execute(request));
  REQUIRE_FALSE(denied.hasValue());
  REQUIRE(denied.error().description ==
          "Simulation denied unregistered network destination: GET https://example.test/value");

  REQUIRE(first.log() == std::vector<LogEntry>{LogEntry{1234, "GET", "https://example.test/value", true}});
  REQUIRE(second.log() == std::vector<LogEntry>{LogEntry{1234, "GET", "https://example.test/value", false}});
}

TEST_CASE("matches JSON routes by method and origin plus path", "[simulation-network]") {
  Run run({json("GET", "https://example.test/value", schema::Json{{"ok", true}})}, [] { return 1.0; });
  const auto wrongMethod = runAwaitable(run.execute(Request{"POST", "https://example.test/value", {}, std::nullopt}));
  REQUIRE_FALSE(wrongMethod.hasValue());
  const auto matched = runAwaitable(run.execute(Request{"GET", "https://example.test/value?x=1", {}, std::nullopt}));
  REQUIRE(matched.hasValue());
  REQUIRE(run.log().size() == 2);
  REQUIRE(run.log()[0].url == "https://example.test/value");
  REQUIRE(run.log()[1].url == "https://example.test/value?x=1");
}
