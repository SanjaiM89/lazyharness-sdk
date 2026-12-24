#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "util/canonical_json.hpp"
#include "util/gateway_url.hpp"
#include "util/lazy.hpp"
#include "util/token.hpp"
#include "util/wildcard.hpp"

namespace {

using lazycode::schema::Json;
using lazycode::util::canonicalJson;
using lazycode::util::gatewayURL;
using lazycode::util::wildcard::match;

}  // namespace

TEST_CASE("canonical JSON sorts keys and omits whitespace", "[core-util]") {
  const Json value = Json::parse(R"({"b":[1,{"z":null,"a":true}],"a":"x"})");
  REQUIRE(canonicalJson(value) == R"({"a":"x","b":[1,{"a":true,"z":null}]})");
}

TEST_CASE("gatewayURL normalizes http(s) origins and strips a path suffix", "[core-util]") {
  REQUIRE_FALSE(gatewayURL("ftp://example.com", "/v1").has_value());
  REQUIRE_FALSE(gatewayURL("not a url", "/v1").has_value());
  REQUIRE(gatewayURL(" https://Example.COM:443/v1/?x=1#y ", "/v1") == "https://example.com");
  REQUIRE(gatewayURL("http://example.com:80/api/v1/", "/v1") == "http://example.com/api");
  REQUIRE(gatewayURL("http://example.com:8080/v1", "/v1") == "http://example.com:8080");
  REQUIRE(gatewayURL("https://example.com", "/v1") == "https://example.com");
}

TEST_CASE("lazy evaluates its thunk once", "[core-util]") {
  int calls = 0;
  auto value = lazycode::util::lazy([&calls] {
    ++calls;
    return 42;
  });
  REQUIRE(value() == 42);
  REQUIRE(value() == 42);
  REQUIRE(calls == 1);
}

TEST_CASE("token estimate rounds characters to quarter tokens", "[core-util]") {
  REQUIRE(lazycode::util::token::estimate(std::string("abc")) == 1);
  REQUIRE(lazycode::util::token::estimate(std::string("")) == 0);
  REQUIRE(lazycode::util::token::estimate(std::string("abcdefgh")) == 2);
}

TEST_CASE("wildcard matches slashes and trailing optional tails", "[core-util]") {
  REQUIRE(match("src/app/main.ts", "src/*/main.ts"));
  REQUIRE(match("src/app/main.ts", "src/**"));
  REQUIRE(match("src/app", "src/app *"));
  REQUIRE(match("src/app main.ts", "src/app *"));
  REQUIRE(match("src/app/main.ts", "src/app*"));
  REQUIRE_FALSE(match("src/app/main.ts", "src/other"));
  REQUIRE(match("a\\b\\c", "a/b/*"));
  REQUIRE(match("ABC", "abc", true));
  REQUIRE_FALSE(match("ABC", "abc"));
  REQUIRE(match("a\nb", "a*b"));
  REQUIRE(match("file1", "file?"));
}
