#include <catch2/catch_test_macros.hpp>

#include <string>

#include "ai/protocols/utils/gemini_json_schema.hpp"

namespace {

namespace g = lazycode::ai::protocols::utils::gemini_json_schema;
using Json = lazycode::schema::Json;

}  // namespace

TEST_CASE("filters required to declared properties", "[gemini-json-schema]") {
  const auto out = g::normalize(Json{
      {"type", "object"},
      {"properties", {{"a", {{"type", "string"}}}}},
      {"required", {"a", "b"}},
  });
  REQUIRE(out["required"] == Json::array({"a"}));
}

TEST_CASE("converts boolean exclusive bounds", "[gemini-json-schema]") {
  auto out = g::normalize(Json{{"type", "number"}, {"minimum", 3}, {"exclusiveMinimum", true}});
  REQUIRE(out["exclusiveMinimum"] == Json(3));
  REQUIRE(!out.contains("minimum"));

  out = g::normalize(Json{{"type", "number"}, {"maximum", 5}, {"exclusiveMaximum", true}});
  REQUIRE(out["exclusiveMaximum"] == Json(5));
  REQUIRE(!out.contains("maximum"));

  out = g::normalize(Json{{"type", "number"}, {"minimum", 2}, {"exclusiveMinimum", false}});
  REQUIRE(out["minimum"] == Json(2));
  REQUIRE(!out.contains("exclusiveMinimum"));
}

TEST_CASE("converts tuple items to prefix items", "[gemini-json-schema]") {
  const auto out = g::normalize(Json{
      {"type", "array"},
      {"items", {Json{{"type", "string"}}, Json{{"type", "number"}}}},
      {"additionalItems", {{"type", "boolean"}}},
  });
  REQUIRE(out["prefixItems"] == Json::array({Json{{"type", "string"}}, Json{{"type", "number"}}}));
  REQUIRE(out["items"] == Json{{"type", "boolean"}});
}

TEST_CASE("recurses into schema maps and keeps data values", "[gemini-json-schema]") {
  const auto out = g::normalize(Json{
      {"type", "object"},
      {"default", {{"type", "string"}}},
      {"properties",
       {{"a",
         {{"type", "object"},
          {"properties", {{"b", {{"type", "string"}}}}},
          {"required", {"b", "c"}}}}}},
  });
  REQUIRE(out["properties"]["a"]["required"] == Json::array({"b"}));
  // `default` is data, not a schema: it is passed through untouched.
  REQUIRE(out["default"] == Json{{"type", "string"}});
}

TEST_CASE("cuts unsafe recursive refs", "[gemini-json-schema]") {
  Json node;
  node["type"] = "object";
  node["properties"] = Json{
      {"optionalChild", {{"$ref", "#/$defs/Node"}}},
      {"requiredChild", {{"$ref", "#/$defs/Node"}}},
  };
  node["required"] = Json{"requiredChild"};
  const auto out = g::normalize(Json{{"$defs", {{"Node", node}}}});

  // Through an optional property the loop is safe; through a required one it is cut.
  REQUIRE(out["$defs"]["Node"]["properties"]["optionalChild"]["$ref"] == "#/$defs/Node");
  REQUIRE(out["$defs"]["Node"]["properties"]["requiredChild"] == Json::object());
}

TEST_CASE("normalizes non-objects to an empty schema", "[gemini-json-schema]") {
  REQUIRE(g::normalize(Json::array()) == Json::object());
  REQUIRE(g::normalize(Json("text")) == Json::object());
}
