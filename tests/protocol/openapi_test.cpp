#include <catch2/catch_test_macros.hpp>

#include <regex>
#include <string>
#include <vector>

#include "protocol/openapi.hpp"

using lazycode::protocol::liftParameterDescriptions;
using lazycode::protocol::stabilizeOpenApi;
using lazycode::schema::Json;

namespace {

Json operation(const Json &parameter) { return Json{{"paths", Json{{"/test", Json{{"get", Json{{"parameters", Json::array({parameter})}}}}}}}}; }

}  // namespace

TEST_CASE("moves a schema description onto the parameter", "[protocol-openapi]") {
  REQUIRE(liftParameterDescriptions(operation(Json{
              {"name", "limit"},
              {"in", "query"},
              {"schema", Json{{"anyOf", Json::array({Json{{"type", "string"}}})}, {"description", "Page size."}}},
          })) ==
          operation(Json{
              {"name", "limit"},
              {"in", "query"},
              {"description", "Page size."},
              {"schema", Json{{"anyOf", Json::array({Json{{"type", "string"}}})}}},
          }));
}

TEST_CASE("moves a key description out of allOf and unwraps a lone reference", "[protocol-openapi]") {
  REQUIRE(liftParameterDescriptions(operation(Json{
              {"name", "sessionID"},
              {"in", "path"},
              {"schema", Json{{"allOf", Json::array({Json{{"$ref", "#/components/schemas/Session.ID"}},
                                                      Json{{"description", "Session ID."}}})}}},
          })) ==
          operation(Json{
              {"name", "sessionID"},
              {"in", "path"},
              {"description", "Session ID."},
              {"schema", Json{{"$ref", "#/components/schemas/Session.ID"}}},
          }));
  REQUIRE(liftParameterDescriptions(operation(Json{
              {"name", "name"},
              {"in", "query"},
              {"schema", Json{{"type", "string"}, {"allOf", Json::array({Json{{"description", "Name."}}})}}},
          })) ==
          operation(Json{
              {"name", "name"},
              {"in", "query"},
              {"description", "Name."},
              {"schema", Json{{"type", "string"}}},
          }));
}

TEST_CASE("keeps a description already on the parameter", "[protocol-openapi]") {
  const Json document = operation(Json{
      {"name", "cursor"},
      {"in", "query"},
      {"description", "Cursor."},
      {"schema", Json{{"type", "string"}}},
  });
  REQUIRE(liftParameterDescriptions(document) == document);
}

// ---------------------------------------------------------------------------
// openapi-stabilize.test.ts
// ---------------------------------------------------------------------------

namespace {

Json ref(const std::string &name) { return Json{{"$ref", "#/components/schemas/" + name}}; }

std::vector<std::string> keysOf(const Json &schemas) {
  std::vector<std::string> keys;
  for (const auto &[key, value] : schemas.items()) keys.push_back(key);
  return keys;
}

Json withSchemas(const Json &schemas) { return Json{{"components", Json{{"schemas", schemas}}}}; }

}  // namespace

TEST_CASE("content-addresses anonymous components without changing reference siblings", "[protocol-openapi]") {
  const Json result = stabilizeOpenApi(Json{
      {"components",
       Json{{"schemas", Json{
                           {"Union_", Json{{"anyOf", Json::array({Json{{"type", "string"}}, Json{{"type", "null"}}})}}},
                           {"Union_2", Json{{"type", "number"}}},
                           {"OAuth_2", Json{{"type", "string"}}},
                       }}}},
      {"paths", Json{{"/test", Json{{"schema", Json{{"$ref", "#/components/schemas/Union_"},
                                                       {"description", "nullable value"}}}}}}},
  });
  REQUIRE(result["paths"]["/test"]["schema"]["description"] == "nullable value");
  REQUIRE(std::regex_match(result["paths"]["/test"]["schema"]["$ref"].get<std::string>(),
                           std::regex(R"(^#/components/schemas/Union_[a-f0-9]{12}$)")));
  REQUIRE(result["components"]["schemas"]["OAuth_2"] == Json{{"type", "string"}});
}

TEST_CASE("keeps anonymous names stable across encounter order and nested ordinals", "[protocol-openapi]") {
  const auto generate = [](const std::string &nested, const std::string &parent) {
    return stabilizeOpenApi(withSchemas(Json{
        {"Union_", Json{{"type", "boolean"}}},
        {"Arrays_", Json{{"type", "array"}, {"items", Json{{"type", "boolean"}}}}},
        {parent, Json{{"type", "array"}, {"items", ref(nested)}}},
        {nested, Json{{"type", "string"}}},
    }));
  };
  REQUIRE(generate("Union_1", "Arrays_2") == generate("Union_9", "Arrays_7"));
}

TEST_CASE("merges structurally identical anonymous components", "[protocol-openapi]") {
  const Json result = stabilizeOpenApi(withSchemas(Json{
      {"Union_", Json{{"type", "string"}}},
      {"Union_2", Json{{"type", "string"}}},
  }));
  REQUIRE(keysOf(result["components"]["schemas"]).size() == 1);
}

TEST_CASE("includes reference siblings in anonymous component hashes", "[protocol-openapi]") {
  const Json result = stabilizeOpenApi(withSchemas(Json{
      {"Union_", Json{{"type", "string"}}},
      {"Arrays_", Json{{"type", "array"}, {"items", Json{{"$ref", "#/components/schemas/Union_"}, {"description", "first"}}}}},
      {"Arrays_2", Json{{"type", "array"}, {"items", Json{{"$ref", "#/components/schemas/Union_"}, {"description", "second"}}}}},
  }));
  size_t count = 0;
  for (const std::string &key : keysOf(result["components"]["schemas"])) {
    if (key.starts_with("Arrays_")) count++;
  }
  REQUIRE(count == 2);
}

TEST_CASE("content-addresses encounter-order names of encoded variants", "[protocol-openapi]") {
  const auto generate = [](const std::string &one, const std::string &two) {
    return stabilizeOpenApi(withSchemas(Json{
        {one, Json{{"type", "number"}, {"enum", Json::array({1})}}},
        {two, Json{{"type", "number"}, {"enum", Json::array({2})}}},
        {"Event", Json{{"anyOf", Json::array({ref(one), ref(two)})}}},
    }));
  };
  const Json result = generate("Event.VersionEncoded_47", "Event.VersionEncoded_37");
  REQUIRE(result == generate("Event.VersionEncoded_3", "Event.VersionEncoded_9"));
  size_t count = 0;
  for (const std::string &key : keysOf(result["components"]["schemas"])) {
    if (std::regex_match(key, std::regex(R"(^Event\.VersionEncoded_[a-f0-9]{12}$)"))) count++;
  }
  REQUIRE(count == 2);
}

TEST_CASE("folds numbered copies of a named component only when they are deeply equal", "[protocol-openapi]") {
  const Json result = stabilizeOpenApi(Json{
      {"components",
       Json{{"schemas", Json{
                           {"Info", Json{{"type", "object"}, {"properties", Json{{"content", ref("Content")}}}, {"required", Json::array({"content"})}}},
                           {"Info_1", Json{{"required", Json::array({"content"})}, {"properties", Json{{"content", ref("Content_1")}}}, {"type", "object"}}},
                           {"Content", Json{{"type", "string"}}},
                           {"Content_1", Json{{"type", "string"}}},
                           {"Field", Json{{"type", "object"}, {"properties", Json{{"value", ref("Value")}}}}},
                           {"Field_1", Json{{"type", "object"}, {"properties", Json{{"value", ref("Value_1")}}}}},
                           {"Value", Json{{"type", "string"}, {"enum", Json::array({"a", "b"})}}},
                           {"Value_1", Json{{"type", "string"}, {"enum", Json::array({"b", "a"})}}},
                       }}}},
      {"paths", Json{{"/info", Json{{"schema", ref("Info_1")}}}, {"/field", Json{{"schema", ref("Field_1")}}}}},
  });
  std::vector<std::string> names = keysOf(result["components"]["schemas"]);
  REQUIRE(names == std::vector<std::string>{"Content", "Field", "Field_1", "Info", "Value", "Value_1"});
  REQUIRE(result["paths"]["/info"]["schema"] == ref("Info"));
  REQUIRE(result["paths"]["/field"]["schema"] == ref("Field_1"));
  REQUIRE(result["components"]["schemas"]["Field_1"] ==
          Json{{"type", "object"}, {"properties", Json{{"value", ref("Value_1")}}}});
}

TEST_CASE("preserves authored synthetic-looking names without an anonymous family root", "[protocol-openapi]") {
  const Json result = stabilizeOpenApi(withSchemas(Json{{"Union_2", Json{{"type", "string"}}}}));
  REQUIRE(result["components"]["schemas"]["Union_2"] == Json{{"type", "string"}});
}

TEST_CASE("folds a chain of copies onto the original without leaving a dangling reference", "[protocol-openapi]") {
  const Json result = stabilizeOpenApi(withSchemas(Json{
      {"OAuth", Json{{"type", "string"}}},
      {"OAuth_2", Json{{"type", "string"}}},
      {"OAuth_2_1", Json{{"type", "string"}}},
      {"Holder", Json{{"type", "array"}, {"items", Json::array({ref("OAuth_2_1")})}}},
  }));
  REQUIRE(keysOf(result["components"]["schemas"]) == std::vector<std::string>{"Holder", "OAuth"});
  REQUIRE(result["components"]["schemas"]["Holder"]["items"][0]["$ref"] == "#/components/schemas/OAuth");
}

TEST_CASE("names an unsuffixed encoded variant by content when suffixed siblings exist", "[protocol-openapi]") {
  const auto generate = [](const std::vector<int> &versions) {
    Json schemas = Json::object();
    for (size_t index = 0; index < versions.size(); index++) {
      const std::string name = index == 0 ? "Event.VersionEncoded" : "Event.VersionEncoded_" + std::to_string(index);
      schemas[name] = Json{{"enum", Json::array({versions[index]})}};
    }
    return stabilizeOpenApi(withSchemas(schemas))["components"]["schemas"];
  };
  const Json forward = generate({2, 1});
  const Json reversed = generate({1, 2});
  REQUIRE(!forward.contains("Event.VersionEncoded"));
  REQUIRE(forward == reversed);
}
