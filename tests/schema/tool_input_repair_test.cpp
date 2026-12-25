#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <utility>

#include "schema/tool_input_repair.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::tool_input_repair;

namespace {

Json object(Json properties) {
  return Json{{"type", "object"}, {"properties", std::move(properties)}};
}

Json object(Json properties, Json required) {
  Json out = object(std::move(properties));
  out["required"] = std::move(required);
  return out;
}

struct RunResult {
  Json input;
  bool changed = false;
};

// Mirrors the upstream unit-test `run` helper: the event carries `info`, so
// the plugin repairs with that tool's schema and applies shell's cwd rename.
RunResult run(const Json &input, const Json &schema, const std::string &id = "test") {
  Tool tool{.id = id, .name = id, .nameSpace = std::nullopt, .inputSchema = schema};
  BeforeEvent event{.tool = id, .info = tool, .codemode = false, .input = input};
  BeforeResult result = before(event, {tool});

  bool changed = false;
  Json current = input;
  if (id == "shell") {
    Result renamed = renameCwd(current);
    changed = changed || renamed.changed;
    current = std::move(renamed.value);
  }
  if (schema.is_object() && schema.contains("type") && schema["type"].is_string() &&
      schema["type"].get<std::string>() == "object") {
    Result repaired = repair(current, schema, schema, 0);
    changed = changed || repaired.changed;
  }
  return RunResult{std::move(result.event.input), changed};
}

}  // namespace

TEST_CASE("preserves valid input identity, nested containers, and unknown properties", "[tool-input-repair]") {
  Json nested = Json{{"enabled", true}};
  Json items = Json::array({2, 3});
  Json input = Json{{"count", 2}, {"nested", nested}, {"items", items}, {"extra", "keep"}};
  Json schema = object(Json{
      {"count", Json{{"type", "integer"}}},
      {"nested", object(Json{{"enabled", Json{{"type", "boolean"}}}})},
      {"items", Json{{"type", "array"}, {"items", Json{{"type", "number"}}}}},
  });

  RunResult result = run(input, schema);
  CHECK_FALSE(result.changed);
  CHECK(result.input == input);

  CHECK_FALSE(repair(nested, schema["properties"]["nested"]).changed);
  CHECK_FALSE(repair(items, schema["properties"]["items"]).changed);
}

TEST_CASE("parses root objects and repairs nested stringified containers", "[tool-input-repair]") {
  Json schema = object(Json{
      {"count", Json{{"type", "integer"}}},
      {"item", object(Json{{"enabled", Json{{"type", "boolean"}}}})},
      {"list", Json{{"type", "array"}, {"items", Json{{"type", "integer"}}}}},
  });

  const std::string stringified =
      R"({"count":"2","item":"{\"enabled\":\"false\"}","list":"[\"3\"]"})";
  RunResult parsed = run(Json(stringified), schema);
  CHECK(parsed.input == Json{
                           {"count", 2},
                           {"item", Json{{"enabled", false}}},
                           {"list", Json::array({3})},
                       });

  RunResult broken = run(Json("{broken"), schema);
  CHECK_FALSE(broken.changed);
  CHECK(broken.input == Json("{broken"));

  RunResult arrayRoot = run(Json("[]"), schema);
  CHECK_FALSE(arrayRoot.changed);
  CHECK(arrayRoot.input == Json("[]"));

  RunResult nullRoot = run(Json(nullptr), schema);
  CHECK_FALSE(nullRoot.changed);
  CHECK(nullRoot.input.is_null());
}

TEST_CASE("removes extras only from explicitly closed objects without mutating inputs", "[tool-input-repair]") {
  Json input = Json{
      {"known", "2"},
      {"extra", true},
      {"closed", Json{{"keep", "3"}, {"extra", true}}},
      {"open", Json{{"keep", "4"}, {"extra", true}}},
      {"items", Json::array({Json{{"keep", "5"}, {"extra", true}}})},
  };
  Json closed = object(Json{{"keep", Json{{"type", "integer"}}}});
  closed["additionalProperties"] = false;
  Json schema = object(Json{
      {"known", Json{{"type", "integer"}}},
      {"closed", closed},
      {"open", object(Json{{"keep", Json{{"type", "integer"}}}})},
      {"items", Json{{"type", "array"}, {"items", closed}}},
  });
  schema["additionalProperties"] = false;

  RunResult result = run(input, schema);
  CHECK(result.changed);
  CHECK(result.input == Json{
                            {"known", 2},
                            {"closed", Json{{"keep", 3}}},
                            {"open", Json{{"keep", 4}, {"extra", true}}},
                            {"items", Json::array({Json{{"keep", 5}}})},
                        });

  CHECK(input["known"] == "2");
  CHECK(input["extra"] == true);
  CHECK(input["closed"]["extra"] == true);
  CHECK(input["items"][0]["extra"] == true);

  Json emptyClosed = object(Json::object());
  emptyClosed["additionalProperties"] = false;
  RunResult emptied = run(Json{{"extra", true}}, emptyClosed);
  CHECK(emptied.input == Json::object());

  // Only shell keeps a `cwd` as its `workdir`; other tools drop it like any extra key.
  Json shell = object(Json{
      {"command", Json{{"type", "string"}}},
      {"workdir", Json{{"type", "string"}}},
  });
  shell["additionalProperties"] = false;
  RunResult shellResult = run(Json{{"command", "pwd"}, {"cwd", "/w"}}, shell, "shell");
  CHECK(shellResult.input == Json{{"command", "pwd"}, {"workdir", "/w"}});

  RunResult otherResult = run(Json{{"command", "pwd"}, {"cwd", "/w"}}, shell);
  CHECK(otherResult.input == Json{{"command", "pwd"}});
}

TEST_CASE("preserves unknown keys when patterned ownership cannot be determined", "[tool-input-repair]") {
  Json input = Json{{"known", 1}, {"match", "2"}, {"extra", true}};
  Json schema = object(Json{{"known", Json{{"type", "integer"}}}});
  schema["additionalProperties"] = false;
  schema["patternProperties"] = Json{{"^match$", Json{{"type", "integer"}}}};

  RunResult result = run(input, schema);
  CHECK_FALSE(result.changed);
  CHECK(result.input == input);
  CHECK(result.input["match"] == "2");
  CHECK(result.input["extra"] == true);
}

TEST_CASE("preserves properties that may belong to composed object schemas", "[tool-input-repair]") {
  Json input = Json{{"name", "example"}, {"extra", true}};
  for (const std::string keyword : {"allOf", "anyOf", "oneOf"}) {
    Json schema = Json{
        {"type", "object"},
        {"additionalProperties", false},
    };
    schema[keyword] = Json::array({object(Json{{"name", Json{{"type", "string"}}}})});
    RunResult result = run(input, schema);
    CHECK_FALSE(result.changed);
    CHECK(result.input == input);
  }
}

TEST_CASE("removes only optional nonnullable nulls and non-object empty placeholders", "[tool-input-repair]") {
  Json input = Json{
      {"optional", nullptr},
      {"required", nullptr},
      {"nullable", nullptr},
      {"union", nullptr},
      {"constant", nullptr},
      {"permissive", nullptr},
      {"referenced", nullptr},
      {"placeholder", Json::object()},
      {"array", Json::object()},
      {"requiredPlaceholder", Json::object()},
      {"object", Json::object()},
      {"unknown", nullptr},
  };
  Json schema = object(
      Json{
          {"optional", Json{{"type", "string"}}},
          {"required", Json{{"type", "string"}}},
          {"nullable", Json{{"type", "string"}, {"nullable", true}}},
          {"union", Json{{"anyOf", Json::array({Json{{"type", "integer"}}, Json{{"type", "null"}}})}}},
          {"constant", Json{{"anyOf", Json::array({Json{{"type", "integer"}}, Json{{"const", nullptr}}})}}},
          {"permissive", Json{{"anyOf", Json::array({Json{{"type", "integer"}}, Json(true)})}}},
          {"referenced",
           Json{{"anyOf", Json::array({Json{{"type", "integer"}}, Json{{"$ref", "#/$defs/nullable"}}})}}},
          {"placeholder", Json{{"type", "integer"}}},
          {"array", Json{{"type", "array"}, {"items", Json{{"type", "string"}}}}},
          {"requiredPlaceholder", Json{{"type", "boolean"}}},
          {"object", Json{{"type", "object"}}},
          {"unknown", Json::object()},
      },
      Json::array({"required", "requiredPlaceholder"}));

  RunResult result = run(input, schema);
  CHECK(result.changed);
  CHECK(result.input == Json{
                           {"required", nullptr},
                           {"nullable", nullptr},
                           {"union", nullptr},
                           {"constant", nullptr},
                           {"permissive", nullptr},
                           {"referenced", nullptr},
                           {"requiredPlaceholder", Json::object()},
                           {"object", Json::object()},
                           {"unknown", nullptr},
                       });
  CHECK(input["optional"].is_null());
  CHECK(input["placeholder"] == Json::object());
}

TEST_CASE("preserves nulls whose validity is hidden inside compositions", "[tool-input-repair]") {
  Json input = Json{
      {"wrapped", nullptr},
      {"enumerated", nullptr},
      {"permissive", nullptr},
      {"constant", nullptr},
  };
  Json schema = object(Json{
      {"wrapped", Json{{"anyOf", Json::array({Json{{"type", Json::array({"string", "null"})}}})}}},
      {"enumerated",
       Json{{"anyOf", Json::array({Json{{"enum", Json::array({nullptr, "keep"})}}})}}},
      {"permissive", Json{{"anyOf", Json::array({Json::object()})}}},
      {"constant", Json{{"type", "string"}, {"const", "keep"}}},
  });

  RunResult result = run(input, schema);
  CHECK_FALSE(result.changed);
  CHECK(result.input == input);
}

TEST_CASE("preserves optional-looking nulls when the parent composes requirements", "[tool-input-repair]") {
  Json input = Json{{"value", nullptr}};
  Json schema = object(Json{{"value", Json{{"type", "string"}}}});
  schema["allOf"] = Json::array({Json{{"required", Json::array({"value"})}}});

  RunResult result = run(input, schema);
  CHECK_FALSE(result.changed);
  CHECK(result.input == input);
}

TEST_CASE("coerces numeric and boolean strings while preserving invalid and existing values",
          "[tool-input-repair]") {
  Json input = Json{
      {"number", "1.5"},
      {"integer", "42"},
      {"enabled", "true"},
      {"disabled", "false"},
      {"valid", 3},
      {"empty", " "},
      {"infinite", "Infinity"},
      {"fractional", "1.5"},
      {"unsafe", "9007199254740992"},
      {"uppercase", "TRUE"},
  };
  Json schema = object(Json{
      {"number", Json{{"type", "number"}}},
      {"integer", Json{{"type", "integer"}}},
      {"enabled", Json{{"type", "boolean"}}},
      {"disabled", Json{{"type", "boolean"}}},
      {"valid", Json{{"type", "integer"}}},
      {"empty", Json{{"type", "number"}}},
      {"infinite", Json{{"type", "number"}}},
      {"fractional", Json{{"type", "integer"}}},
      {"unsafe", Json{{"type", "integer"}}},
      {"uppercase", Json{{"type", "boolean"}}},
  });

  RunResult result = run(input, schema);
  CHECK(result.changed);
  Json expected = input;
  expected["number"] = 1.5;
  expected["integer"] = 42;
  expected["enabled"] = true;
  expected["disabled"] = false;
  CHECK(result.input == expected);
}

TEST_CASE("wraps compatible scalars after repairing array items", "[tool-input-repair]") {
  Json input = Json{
      {"text", "one"},
      {"integer", "42"},
      {"boolean", "false"},
      {"item", R"({"count":"2"})"},
      {"incompatible", 2},
      {"fractional", 1.5},
      {"unconstrained", "4"},
  };
  Json schema = object(Json{
      {"text", Json{{"type", "array"}, {"items", Json{{"type", "string"}}}}},
      {"integer", Json{{"type", "array"}, {"items", Json{{"type", "integer"}}}}},
      {"boolean", Json{{"type", "array"}, {"items", Json{{"type", "boolean"}}}}},
      {"item",
       Json{{"type", "array"}, {"items", object(Json{{"count", Json{{"type", "integer"}}}})}}},
      {"incompatible", Json{{"type", "array"}, {"items", Json{{"type", "string"}}}}},
      {"fractional", Json{{"type", "array"}, {"items", Json{{"type", "integer"}}}}},
      {"unconstrained", Json{{"type", "array"}}},
  });

  RunResult result = run(input, schema);
  CHECK(result.changed);
  CHECK(result.input == Json{
                           {"text", Json::array({"one"})},
                           {"integer", Json::array({42})},
                           {"boolean", Json::array({false})},
                           {"item", Json::array({Json{{"count", 2}}})},
                           {"incompatible", 2},
                           {"fractional", 1.5},
                           {"unconstrained", "4"},
                       });
}

TEST_CASE("repairs nested question-like inputs without mutating original containers", "[tool-input-repair]") {
  Json question = Json{
      {"question", "Pick one"},
      {"multiple", "false"},
      {"options", Json{{"label", "First"}, {"description", nullptr}}},
  };
  Json input = Json{{"questions", Json::array({question})}};
  Json schema = object(Json{
      {"questions",
       Json{{"type", "array"},
            {"items",
             object(Json{
                 {"question", Json{{"type", "string"}}},
                 {"multiple", Json{{"type", "boolean"}}},
                 {"options",
                  Json{{"type", "array"},
                       {"items", object(Json{
                                     {"label", Json{{"type", "string"}}},
                                     {"description", Json{{"type", "string"}}},
                                 },
                                 Json::array({"label"}))}}},
             })}}},
  });

  RunResult result = run(input, schema);
  CHECK(result.changed);
  CHECK(result.input == Json{
                           {"questions",
                            Json::array({Json{
                                {"question", "Pick one"},
                                {"multiple", false},
                                {"options", Json::array({Json{{"label", "First"}}})},
                            }})},
                       });
  REQUIRE(input["questions"].is_array());
  CHECK(input["questions"][0]["options"]["description"].is_null());
}

TEST_CASE("repairs unique nullable alternatives while preserving accepted union values", "[tool-input-repair]") {
  Json input = Json{
      {"number", "2"},
      {"boolean", "false"},
      {"nullable", nullptr},
      {"typed", "3"},
      {"typedBoolean", "true"},
      {"accepted", "4"},
      {"valid", 5},
  };
  Json schema = object(Json{
      {"number", Json{{"anyOf", Json::array({Json{{"type", "number"}}, Json{{"type", "null"}}})}}},
      {"boolean", Json{{"oneOf", Json::array({Json{{"type", "boolean"}}, Json{{"type", "null"}}})}}},
      {"nullable", Json{{"anyOf", Json::array({Json{{"type", "number"}}, Json{{"type", "null"}}})}}},
      {"typed", Json{{"type", Json::array({"integer", "null"})}}},
      {"typedBoolean", Json{{"type", Json::array({"boolean", "null"})}}},
      {"accepted", Json{{"anyOf", Json::array({Json{{"type", "string"}}, Json{{"type", "number"}}})}}},
      {"valid", Json{{"type", Json::array({"number", "null"})}}},
  });

  RunResult result = run(input, schema);
  CHECK(result.changed);
  Json expected = input;
  expected["number"] = 2;
  expected["boolean"] = false;
  expected["typed"] = 3;
  expected["typedBoolean"] = true;
  CHECK(result.input == expected);
}

TEST_CASE("repairs tuple positions and rest items while preserving valid array identity", "[tool-input-repair]") {
  Json valid = Json::array({2, false});
  Json input = Json{
      {"prefix", Json::array({"2", "false", "3"})},
      {"draft", R"(["4","true"])"},
      {"valid", valid},
      {"scalar", "5"},
  };
  Json tupleSchema = Json{{"type", "array"}, {"prefixItems", Json::array({Json{{"type", "integer"}}, Json{{"type", "boolean"}}})}};
  Json schema = object(Json{
      {"prefix",
       Json{{"type", "array"},
            {"prefixItems", Json::array({Json{{"type", "integer"}}, Json{{"type", "boolean"}}})},
            {"items", Json{{"type", "number"}}}}},
      {"draft",
       Json{{"type", "array"},
            {"items", Json::array({Json{{"type", "integer"}}, Json{{"type", "boolean"}}})}}},
      {"valid", tupleSchema},
      {"scalar", Json{{"type", "array"}, {"prefixItems", Json::array({Json{{"type", "integer"}}})}}},
  });

  RunResult result = run(input, schema);
  CHECK(result.changed);
  CHECK(result.input == Json{
                           {"prefix", Json::array({2, false, 3})},
                           {"draft", Json::array({4, true})},
                           {"valid", valid},
                           {"scalar", "5"},
                       });
  CHECK(result.input["valid"] == valid);
  Result validOnly = repair(valid, tupleSchema);
  CHECK_FALSE(validOnly.changed);
  CHECK(validOnly.value == valid);
  CHECK(input["prefix"] == Json::array({"2", "false", "3"}));
}

TEST_CASE("repairs typed dictionaries and straightforward local references", "[tool-input-repair]") {
  Json input = Json{
      {"modern", "2"},
      {"legacy", "false"},
      {"nested", Json{{"count", "3"}}},
      {"dictionary", Json{{"first", "4"}}},
      {"missing", "5"},
      {"pointer", "6"},
      {"escaped", "7"},
  };
  Json schema = object(Json{
      {"modern", Json{{"$ref", "#/$defs/integer"}}},
      {"legacy", Json{{"$ref", "#/definitions/boolean"}}},
      {"nested", Json{{"$ref", "#/$defs/nested"}}},
      {"dictionary", Json{{"type", "object"}, {"additionalProperties", Json{{"$ref", "#/$defs/integer"}}}}},
      {"missing", Json{{"$ref", "#/$defs/missing"}}},
      {"pointer", Json{{"$ref", "#/$defs/nested/properties/count"}}},
      {"escaped", Json{{"$ref", "#/$defs/a~1b~0c"}}},
  });
  schema["$defs"] = Json{
      {"integer", Json{{"type", "integer"}}},
      {"a/b~c", Json{{"type", "integer"}}},
      {"nested", object(Json{{"count", Json{{"$ref", "#/$defs/integer"}}}})},
  };
  schema["definitions"] = Json{{"boolean", Json{{"type", "boolean"}}}};

  RunResult result = run(input, schema);
  CHECK(result.changed);
  CHECK(result.input == Json{
                           {"modern", 2},
                           {"legacy", false},
                           {"nested", Json{{"count", 3}}},
                           {"dictionary", Json{{"first", 4}}},
                           {"missing", "5"},
                           {"pointer", "6"},
                           {"escaped", 7},
                       });
  CHECK(input["nested"]["count"] == "3");
  CHECK(input["dictionary"]["first"] == "4");
}

TEST_CASE("leaves ambiguous unions, compositions, and unsupported roots unchanged", "[tool-input-repair]") {
  Json input = Json{
      {"numeric", "2"},
      {"objects", Json{{"value", "3"}}},
      {"both", "4"},
      {"composed", "5"},
      {"unknown", "6"},
  };
  Json schema = object(Json{
      {"numeric", Json{{"anyOf", Json::array({Json{{"type", "number"}}, Json{{"type", "integer"}}})}}},
      {"objects",
       Json{{"oneOf", Json::array({
                 object(Json{{"value", Json{{"type", "integer"}}}}, Json::array({"value"})),
                 object(Json{{"value", Json{{"type", "number"}}}}, Json::array({"value"})),
             })}}},
      {"both",
       Json{{"anyOf", Json::array({Json{{"type", "integer"}}})},
            {"oneOf", Json::array({Json{{"type", "integer"}}})}}},
      {"composed", Json{{"allOf", Json::array({Json{{"type", "integer"}}})}}},
      {"unknown", Json::object()},
  });

  RunResult result = run(input, schema);
  CHECK_FALSE(result.changed);
  CHECK(result.input == input);

  RunResult propertiesOnly = run(input, Json{{"properties", Json{{"numeric", Json{{"type", "integer"}}}}}});
  CHECK_FALSE(propertiesOnly.changed);
  CHECK(propertiesOnly.input == input);

  RunResult allOfRoot =
      run(input, Json{{"allOf", Json::array({object(Json{{"numeric", Json{{"type", "integer"}}}})})}});
  CHECK_FALSE(allOfRoot.changed);
  CHECK(allOfRoot.input == input);
}

TEST_CASE("tool input repair selects aliases, qualified tools and after-hook notes", "[tool-input-repair]") {
  Json shellSchema = object(Json{
      {"command", Json{{"type", "string"}}},
      {"workdir", Json{{"type", "string"}}},
  });
  shellSchema["additionalProperties"] = false;
  Tool shell{.id = "shell", .name = "shell", .nameSpace = std::nullopt, .inputSchema = shellSchema};
  BeforeEvent aliasedEvent{
      .tool = "bash",
      .info = std::nullopt,
      .codemode = false,
      .input = Json{{"command", "pwd"}, {"cwd", "/w"}},
  };
  BeforeResult aliased = before(aliasedEvent, {shell});
  REQUIRE(aliased.note.has_value());
  CHECK(aliased.event.tool == "shell");
  CHECK(aliased.event.input == Json{{"command", "pwd"}, {"workdir", "/w"}});
  CHECK(*aliased.note == Note{"bash", "shell", "tools.shell", true});
  CHECK(afterNote(*aliased.note, false) ==
        "<tool-repair>\nThere is no \"bash\" tool, so this ran as \"shell\". Call \"shell\" next time.\n"
        "</tool-repair>");
  CHECK(afterNote(*aliased.note, true) ==
        "<tool-repair>\nThere is no \"bash\" tool, so this ran inside execute as tools.shell(input). "
        "Call it there next time.\n</tool-repair>");

  Tool namespaced{.id = "t1",
                  .name = "my-tool",
                  .nameSpace = std::string("ns"),
                  .inputSchema = object(Json{{"count", Json{{"type", "integer"}}}})};
  BeforeResult selected = before(BeforeEvent{.tool = "ns.my-tool",
                                             .info = std::nullopt,
                                             .codemode = false,
                                             .input = Json{{"count", "2"}}},
                                 {namespaced});
  REQUIRE(selected.note.has_value());
  CHECK(selected.event.input == Json{{"count", 2}});
  CHECK(*selected.note == Note{"ns.my-tool", "t1", "tools.ns[\"my-tool\"]", false});
  CHECK_FALSE(afterNote(*selected.note, false).has_value());
  CHECK(afterNote(*selected.note, true) ==
        "<tool-repair>\nns.my-tool is a Code Mode tool, so this ran inside execute as "
        "tools.ns[\"my-tool\"](input). Call it there next time.\n</tool-repair>");

  BeforeEvent executeEvent{.tool = "execute",
                           .info = shell,
                           .codemode = false,
                           .input = Json{{"code", "return 1"}}};
  BeforeResult execute = before(executeEvent, {shell});
  CHECK_FALSE(execute.note.has_value());
  CHECK(execute.event.tool == "execute");
  CHECK(execute.event.input == executeEvent.input);

  // Without a shell tool the bash name is not aliased; without `info` the
  // tool itself can still be selected from the registry.
  Tool bash{.id = "bash", .name = "bash", .nameSpace = std::nullopt, .inputSchema = shellSchema};
  BeforeResult noShell = before(BeforeEvent{.tool = "bash",
                                           .info = std::nullopt,
                                           .codemode = false,
                                           .input = Json{{"command", "pwd"}}},
                                {bash});
  REQUIRE(noShell.note.has_value());
  CHECK(noShell.event.tool == "bash");
  CHECK(noShell.note->aliased == false);
  CHECK(noShell.note->tool == "bash");
}

TEST_CASE("tool input repair helper preserves cwd rules and note content composition", "[tool-input-repair]") {
  CHECK_FALSE(renameCwd(Json{{"cwd", "/w"}, {"workdir", "/x"}}).changed);
  CHECK_FALSE(renameCwd(Json{{"other", "/w"}}).changed);
  CHECK(toolExpression("plain_name") == "tools.plain_name");
  CHECK(toolExpression("ns.my-tool") == "tools.ns[\"my-tool\"]");
  CHECK(toolExpression("a..b") == "tools.a[\"\"].b");
  CHECK(toolExpression("$root._1") == "tools.$root._1");

  Json content = Json::array({Json{{"type", "text"}, {"text", "body"}}});
  Json unused = 5;
  CHECK(withNoteContent("N", &content, &unused) ==
        Json::array({Json{{"type", "text"}, {"text", "N"}}, Json{{"type", "text"}, {"text", "body"}}}));
  Json text = "plain";
  CHECK(withNoteContent("N", &text, nullptr) ==
        Json::array({Json{{"type", "text"}, {"text", "N"}}, Json{{"type", "text"}, {"text", "plain"}}}));
  Json output = Json{{"a", 1}};
  CHECK(withNoteContent("N", nullptr, &output) ==
        Json::array({Json{{"type", "text"}, {"text", "N"}}, Json{{"type", "text"}, {"text", "{\"a\":1}"}}}));
  CHECK(withNoteContent("N", nullptr, nullptr) ==
        Json::array({Json{{"type", "text"}, {"text", "N"}}, Json{{"type", "text"}, {"text", "undefined"}}}));
  CHECK(failureMessage("N", "boom") == "N\n\nboom");
}
