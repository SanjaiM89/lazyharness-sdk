#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <string>

#include "ai/protocols/utils/partial_json.hpp"

using namespace lazycode::ai::protocols::utils;
using lazycode::schema::Json;

TEST_CASE("parses complete JSON", "[partial-json]") {
  REQUIRE(partial_json::parse(R"({"key":"value","items":[1,true,null]})") ==
          Json{{"key", "value"}, {"items", {1, true, nullptr}}});

  const Json object = partial_json::parse(R"({"__proto__":{"safe":true}})");
  REQUIRE(object.contains("__proto__"));
}

TEST_CASE("parses partial strings", "[partial-json]") {
  REQUIRE(partial_json::parse("\"hello") == Json("hello"));
  REQUIRE(partial_json::parse("\"hello \\u12") == Json("hello "));
  REQUIRE_THROWS_AS(partial_json::parse("\"hello", ~partial_json::Allow::STR), partial_json::PartialJSON);
}

TEST_CASE("repairs invalid escapes and raw control characters", "[partial-json]") {
  REQUIRE(partial_json::parse("{\"path\":\"A\\H\",\"text\":\"first\tsecond\"}") ==
          Json{{"path", "A\\H"}, {"text", "first\tsecond"}});
}

TEST_CASE("preserves prototype keys in partial objects", "[partial-json]") {
  const Json object = partial_json::parse(R"({"__proto__":{"safe":true})");

  REQUIRE(object.contains("__proto__"));
  REQUIRE(object["__proto__"] == Json{{"safe", true}});
}

TEST_CASE("controls partial collection values independently", "[partial-json]") {
  REQUIRE(partial_json::parse("[\"", partial_json::Allow::ARR) == Json::array());
  REQUIRE(partial_json::parse("[\"", partial_json::Allow::ARR | partial_json::Allow::STR) == Json::array({""}));
  REQUIRE(partial_json::parse("{\"key\":\"", partial_json::Allow::OBJ) == Json::object());
  REQUIRE(partial_json::parse("{\"key\":\"", partial_json::Allow::OBJ | partial_json::Allow::STR) ==
          Json{{"key", ""}});
}

TEST_CASE("parses partial literals and numbers", "[partial-json]") {
  REQUIRE(partial_json::parse("nu", partial_json::Allow::NULL_) == Json(nullptr));
  REQUIRE(partial_json::parse("tr", partial_json::Allow::BOOL) == Json(true));
  REQUIRE(partial_json::parse("fa", partial_json::Allow::BOOL) == Json(false));
  REQUIRE(partial_json::parse("1e", partial_json::Allow::NUM) == Json(1));
}

TEST_CASE("distinguishes disallowed partial values from malformed values", "[partial-json]") {
  REQUIRE_THROWS_AS(partial_json::parse("[", partial_json::Allow::STR), partial_json::PartialJSON);
  REQUIRE_THROWS_AS(partial_json::parse("n", ~partial_json::Allow::NULL_), partial_json::MalformedJSON);
}

TEST_CASE("rejects empty input", "[partial-json]") {
  REQUIRE_THROWS_WITH(partial_json::parse("  "), Catch::Matchers::ContainsSubstring("is empty"));
}
