#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "server/options.hpp"

namespace {
using lazycode::schema::Json;
using lazycode::server::decodeServerOptions;
}  // namespace

TEST_CASE("accepts ephemeral port zero", "[server][options]") {
  const auto decoded = decodeServerOptions(Json{{"port", 0}});
  REQUIRE(decoded.has_value());
  REQUIRE(decoded->port == 0);
}

TEST_CASE("rejects ports outside the valid range", "[server][options]") {
  REQUIRE_FALSE(decodeServerOptions(Json{{"port", -1}}).has_value());
  REQUIRE_FALSE(decodeServerOptions(Json{{"port", 65536}}).has_value());
}

TEST_CASE("accepts optional app metadata", "[server][options]") {
  const auto decoded = decodeServerOptions(
      Json{{"app", Json{{"name", "sdk"}, {"version", "1.2.3"}, {"channel", "beta"}}}});
  REQUIRE(decoded.has_value());
  REQUIRE(decoded->app.has_value());
  REQUIRE(decoded->app->name == "sdk");
  REQUIRE(decoded->app->version == "1.2.3");
  REQUIRE(decoded->app->channel == "beta");
}

TEST_CASE("accepts durable event persistence configuration", "[server][options]") {
  const auto decoded = decodeServerOptions(Json{{"events", Json{{"persist", true}}}});
  REQUIRE(decoded.has_value());
  REQUIRE(decoded->events.has_value());
  REQUIRE(decoded->events->persist == true);
}

TEST_CASE("accepts an optional CORS allowlist", "[server][options]") {
  const auto empty = decodeServerOptions(Json::object());
  REQUIRE(empty.has_value());
  REQUIRE_FALSE(empty->cors.has_value());
  const auto none = decodeServerOptions(Json{{"cors", Json::array()}});
  REQUIRE(none.has_value());
  REQUIRE(none->cors == std::vector<std::string>{});
  const auto some = decodeServerOptions(
      Json{{"cors", Json::array({"http://192.168.1.10:3001", "https://example.com"})}});
  REQUIRE(some.has_value());
  REQUIRE(some->cors == std::vector<std::string>{"http://192.168.1.10:3001", "https://example.com"});
  REQUIRE_FALSE(decodeServerOptions(Json{{"cors", "http://192.168.1.10:3001"}}).has_value());
}

TEST_CASE("accepts an embedder fetch and rejects other values", "[server][options]") {
  bool called = false;
  lazycode::server::Fetch fetch = [&called]() { called = true; };
  const auto decoded = decodeServerOptions(Json::object(), fetch);
  REQUIRE(decoded.has_value());
  REQUIRE(decoded->fetch.has_value());
  (*decoded->fetch)();
  REQUIRE(called);
  REQUIRE_FALSE(decodeServerOptions(Json{{"fetch", "https://example.com"}}).has_value());
}
