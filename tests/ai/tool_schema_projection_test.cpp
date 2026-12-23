#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/protocols/utils/tool_schema.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace model = lazycode::ai::model;
namespace schema = lazycode::ai::schema;
namespace projection = lazycode::ai::protocols::utils::tool_schema_projection;

using Json = lazycode::schema::Json;

// A language model on a built-in API whose protocol sets no sanitizer, so the
// model name decides unless compatibility is explicit.
model::Model languageModel(const std::string &id,
                           std::optional<schema::LanguageModelCompatibility> compatibility = std::nullopt) {
  api::LanguageApi value;
  value.name = "chat-completions";
  value.wire = std::make_shared<api::LanguageWire>();
  model::Model out;
  out.kind = api::Kind::language;
  out.id = id;
  out.provider = "openai";
  out.language = model::LanguageFields{.api = value, .compatibility = compatibility};
  return out;
}

schema::ToolEntry definition(const std::string &name, Json inputSchema) {
  schema::ToolDefinition out;
  out.name = name;
  out.description = name + " tool";
  out.inputSchema = std::move(inputSchema);
  return out;
}

Json projected(const Json &inputSchema, const model::Model &model) {
  const auto entries = projection::tools({definition("lookup", inputSchema)}, model);
  return std::get<schema::ToolDefinition>(entries[0]).inputSchema;
}

}  // namespace

TEST_CASE("moonshot strips $ref siblings and converts tuple arrays to a schema object", "[tool-schema]") {
  const Json schema = Json::parse(R"({
    "type": "object",
    "properties": {
      "linked": {"$ref": "#/$defs/Linked", "description": "drop me"},
      "tuple": {"type": "array", "items": [{"type": "string"}, {"type": "number"}]},
      "prefixTuple": {"type": "array", "prefixItems": [{"type": "boolean"}, {"type": "string"}]},
      "closedTuple": {"type": "array", "prefixItems": [{"type": "string"}, {"type": "number"}], "items": false},
      "restTuple": {"type": "array", "prefixItems": [{"type": "string"}], "items": {"type": "number"}},
      "prefixItems": {"type": "string"},
      "unevaluatedItems": {"type": "boolean"},
      "items": {"type": "array", "items": {"type": "string"}},
      "cart": {
        "type": "object",
        "default": {"items": ["a", "b"], "$ref": "#/literal", "count": 1},
        "const": {"enum": ["literal"]},
        "examples": [{"items": ["x", "y"]}]
      }
    },
    "dependentRequired": {"items": ["cart"]},
    "dependencies": {"items": ["cart"], "prefixItems": {"required": ["items"]}}
  })");
  const Json expected = Json::parse(R"({
    "type": "object",
    "properties": {
      "linked": {"$ref": "#/$defs/Linked"},
      "tuple": {"type": "array", "items": {"anyOf": [{"type": "string"}, {"type": "number"}]}},
      "prefixTuple": {"type": "array", "items": {"anyOf": [{"type": "boolean"}, {"type": "string"}]}},
      "closedTuple": {"type": "array", "items": {"anyOf": [{"type": "string"}, {"type": "number"}]}},
      "restTuple": {"type": "array", "items": {"anyOf": [{"type": "string"}, {"type": "number"}]}},
      "prefixItems": {"type": "string"},
      "unevaluatedItems": {"type": "boolean"},
      "items": {"type": "array", "items": {"type": "string"}},
      "cart": {
        "type": "object",
        "default": {"items": ["a", "b"], "$ref": "#/literal", "count": 1},
        "const": {"enum": ["literal"]},
        "examples": [{"items": ["x", "y"]}]
      }
    },
    "dependentRequired": {"items": ["cart"]},
    "dependencies": {"items": ["cart"], "prefixItems": {"required": ["items"]}}
  })");
  REQUIRE(projection::moonshot(schema) == expected);
}

TEST_CASE("moonshot derives a type for untyped enums", "[tool-schema]") {
  const Json schema = Json::parse(R"({
    "type": "object",
    "properties": {
      "kind": {"description": "The kind of flag", "enum": ["boolean", "string"]},
      "level": {"enum": [1, 2.5]},
      "optional": {"enum": [null, "a"]},
      "choice": {"anyOf": [{"enum": [true, false]}, {"type": "null"}]},
      "list": {"type": "array", "items": {"enum": ["x"]}},
      "map": {"type": "object", "additionalProperties": {"enum": ["y"]}},
      "typed": {"type": "string", "enum": ["a", null]},
      "mixed": {"enum": ["a", 1]}
    },
    "$defs": {"Mode": {"enum": ["fast"]}}
  })");
  const Json expected = Json::parse(R"({
    "type": "object",
    "properties": {
      "kind": {"type": "string", "description": "The kind of flag", "enum": ["boolean", "string"]},
      "level": {"type": "number", "enum": [1, 2.5]},
      "optional": {"type": ["string", "null"], "enum": [null, "a"]},
      "choice": {"anyOf": [{"type": "boolean", "enum": [true, false]}, {"type": "null"}]},
      "list": {"type": "array", "items": {"type": "string", "enum": ["x"]}},
      "map": {"type": "object", "additionalProperties": {"type": "string", "enum": ["y"]}},
      "typed": {"type": "string", "enum": ["a", null]},
      "mixed": {"enum": ["a", 1]}
    },
    "$defs": {"Mode": {"type": "string", "enum": ["fast"]}}
  })");
  REQUIRE(projection::moonshot(schema) == expected);
}

TEST_CASE("declares every tool schema root as an object", "[tool-schema]") {
  const auto luna = languageModel("gpt-6-luna");

  REQUIRE(projected({{"type", "object"},
                     {"properties", Json::object()},
                     {"additionalProperties", false},
                     {"description", "No input."}},
                    luna) == Json::parse(R"({
                      "type": "object", "properties": {}, "additionalProperties": false, "description": "No input."
                    })"));
  REQUIRE(projected(Json::object(), luna) == Json::parse(R"({"type": "object"})"));
  REQUIRE(projected({{"description", "Query"}, {"properties", {{"q", {{"type", "string"}}}}}}, luna) ==
          Json::parse(R"({"type": "object", "description": "Query", "properties": {"q": {"type": "string"}}})"));

  const Json unionSchema = Json::parse(
      R"({"anyOf": [{"type": "object", "properties": {"a": {"type": "string"}}},
                     {"type": "object", "properties": {"b": {"type": "string"}}}]})");
  REQUIRE(projected(unionSchema, luna) == Json::parse(R"({"type": "object", "anyOf": [
      {"type": "object", "properties": {"a": {"type": "string"}}},
      {"type": "object", "properties": {"b": {"type": "string"}}}]})"));

  const Json exclusive =
      Json::parse(R"({"oneOf": [{"type": "object"}, {"type": "object", "required": ["a"]}]})");
  REQUIRE(projected(exclusive, luna) == Json::parse(R"({"type": "object", "oneOf": [
      {"type": "object"}, {"type": "object", "required": ["a"]}]})"));

  const Json object = Json::parse(R"({"type": "object", "properties": {}})");
  REQUIRE(projected(object, luna) == object);

  const auto none = languageModel("gpt-6-luna", schema::LanguageModelCompatibility{
                                                    .sanitizer = schema::LanguageModelSanitizerCompatibility::none});
  REQUIRE(projected(Json::object(), none) == Json::parse(R"({"type": "object"})"));
  REQUIRE(projected({{"properties", {{"mode", {{"enum", Json::array({"fast"})}}}}}}, languageModel("kimi-k3")) ==
          Json::parse(R"({"type": "object", "properties": {"mode": {"type": "string", "enum": ["fast"]}}})"));
}

TEST_CASE("selects tool schema handling from the model name unless compatibility is explicit", "[tool-schema]") {
  const Json original = Json::parse(
      R"({"type": "object", "required": ["mode", "missing"], "properties": {"mode": {"enum": ["fast", "safe"]}}})");
  Json gemini = original;
  gemini["required"] = Json::array({"mode"});
  Json moonshot = original;
  moonshot["properties"]["mode"] = Json::parse(R"({"type": "string", "enum": ["fast", "safe"]})");

  const auto explicitSanitizer = [](schema::LanguageModelSanitizerCompatibility value) {
    return schema::LanguageModelCompatibility{.sanitizer = value};
  };

  REQUIRE(projected(original, languageModel("google/Gemini-3.8-Flash")) == gemini);
  REQUIRE(projected(original, languageModel("my-tuned-endpoint",
                                            explicitSanitizer(schema::LanguageModelSanitizerCompatibility::gemini))) ==
          gemini);
  REQUIRE(projected(original, languageModel("google/gemini-3.8-flash",
                                            explicitSanitizer(schema::LanguageModelSanitizerCompatibility::moonshot))) ==
          moonshot);
  REQUIRE(projected(original, languageModel("moonshotai/Kimi-K3")) == moonshot);
  REQUIRE(projected(original, languageModel("google/gemini-3.8-flash",
                                            explicitSanitizer(schema::LanguageModelSanitizerCompatibility::none))) ==
          original);
  REQUIRE(projected(original, languageModel("moonshotai/Kimi-K3",
                                            explicitSanitizer(schema::LanguageModelSanitizerCompatibility::none))) ==
          original);
  REQUIRE(projected(original, languageModel("gpt-6-luna")) == original);
}

TEST_CASE("applies model compatibility without changing schema semantics", "[tool-schema]") {
  const auto kimi = languageModel(
      "kimi-k2", schema::LanguageModelCompatibility{.sanitizer = schema::LanguageModelSanitizerCompatibility::moonshot});
  const Json input = Json::parse(R"({
    "type": "object",
    "anyOf": [{
      "type": "object",
      "properties": {
        "tuple": {"type": "array", "items": [{"type": "string"}, {"type": "number"}]},
        "linked": {"$ref": "#/$defs/Linked", "description": "drop me"}
      }
    }]
  })");
  REQUIRE(projected(input, kimi) == Json::parse(R"({
    "type": "object",
    "anyOf": [{
      "type": "object",
      "properties": {
        "tuple": {"type": "array", "items": {"anyOf": [{"type": "string"}, {"type": "number"}]}},
        "linked": {"$ref": "#/$defs/Linked"}
      }
    }]
  })"));
}
