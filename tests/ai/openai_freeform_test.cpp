#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/protocols/openai_freeform.hpp"
#include "ai/protocols/utils/tool_stream.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/tools.hpp"
#include "schema/codec.hpp"
#include "schema/tool.hpp"

namespace {

namespace freeform = lazycode::ai::protocols::openai_freeform;
namespace schema = lazycode::ai::schema;
namespace tool_stream = lazycode::ai::protocols::utils::tool_stream;
namespace tool = lazycode::schema::tool;

using Json = lazycode::schema::Json;
using FreeformValue = tool::Freeform;

Json inputSchema() {
  return Json::parse(R"({"type": "object", "properties": {"code": {"type": "string"}},
                         "required": ["code"], "additionalProperties": false})");
}

schema::ToolDefinition makeTool(std::optional<FreeformValue> freeform = tool::FreeformText{},
                                Json schema = inputSchema(), std::optional<Json> native = std::nullopt) {
  schema::ToolDefinition out;
  out.name = "run";
  out.description = "Run code";
  out.inputSchema = std::move(schema);
  out.freeform = std::move(freeform);
  out.native = std::move(native);
  return out;
}

const std::vector<std::string> ALL_FORMATS = {"text", "lark", "regex"};

std::optional<freeform::Custom> resolve(const schema::ToolDefinition &definition,
                                       const std::vector<std::string> &formats = ALL_FORMATS) {
  return freeform::resolve(definition, formats);
}

// Splits text into UTF-8 code points (the port's equivalent of JS code-unit chunks).
std::vector<std::string> codePoints(const std::string &text) {
  std::vector<std::string> out;
  size_t index = 0;
  while (index < text.size()) {
    const auto lead = static_cast<unsigned char>(text[index]);
    size_t width = 1;
    if ((lead & 0xE0) == 0xC0) width = 2;
    else if ((lead & 0xF0) == 0xE0) width = 3;
    else if ((lead & 0xF8) == 0xF0) width = 4;
    width = std::min(width, text.size() - index);
    out.push_back(text.substr(index, width));
    index += width;
  }
  return out;
}

tool_stream::PendingTool pending(const std::string &id, const std::string &name, const std::string &input) {
  tool_stream::PendingTool out;
  out.id = id;
  out.name = name;
  out.input = input;
  return out;
}

}  // namespace

TEST_CASE("resolves a freeform tool to its string field", "[openai-freeform]") {
  const freeform::Custom expected{.field = "code",
                                  .format = tool::FreeformText{},
                                  .options = std::nullopt};
  REQUIRE(resolve(makeTool()) == std::optional<freeform::Custom>(expected));
  REQUIRE(!resolve(makeTool(std::nullopt)).has_value());
  REQUIRE(!resolve(makeTool(tool::FreeformText{}, inputSchema(), Json{{"openai", Json::object()}})).has_value());
  Json wrongType = inputSchema();
  wrongType["properties"]["code"] = Json{{"type", "number"}};
  REQUIRE(!resolve(makeTool(tool::FreeformText{}, wrongType)).has_value());
  Json notRequired = inputSchema();
  notRequired["required"] = Json::array();
  REQUIRE(!resolve(makeTool(tool::FreeformText{}, notRequired)).has_value());
  // Naming the only field changes nothing.
  const freeform::Custom named{.field = "code",
                               .format = tool::FreeformText{.field = std::string("code")},
                               .options = std::nullopt};
  REQUIRE(resolve(makeTool(tool::FreeformText{.field = std::string("code")})) ==
          std::optional<freeform::Custom>(named));
}

TEST_CASE("only sends a format the model accepts, and none when the model doesn't say", "[openai-freeform]") {
  REQUIRE(resolve(makeTool(), {"text", "lark"}) ==
          std::optional<freeform::Custom>({.field = "code", .format = tool::FreeformText{}, .options = std::nullopt}));
  REQUIRE(!freeform::resolve(makeTool()).has_value());
  REQUIRE(!resolve(makeTool(), {}).has_value());
  REQUIRE(!resolve(makeTool(), {"regex"}).has_value());
}

TEST_CASE("converts between raw text and the JSON input", "[openai-freeform]") {
  const std::vector<std::string> raw = {"say \"hi\"\n\tdone\\", "naïve 😀 \u2028", std::string("\0 }{ ]", 6)};
  const freeform::Custom custom{.field = "code", .format = tool::FreeformText{}, .options = std::nullopt};
  for (const auto &text : raw) {
    const auto parsed = freeform::parse(custom, text);
    REQUIRE(Json::parse(parsed.input) == Json{{"code", text}});
    REQUIRE(freeform::toRaw(custom, Json{{"code", text}}) == text);
  }
  REQUIRE(freeform::parse(std::nullopt, "x") == freeform::Parsed{.input = R"({"input":"x"})", .header = std::nullopt});
  REQUIRE(freeform::toRaw(custom, Json{{"code", 1}}) == R"({"code":1})");
}

TEST_CASE("streams raw chunks as JSON fragments that add up to the input", "[openai-freeform]") {
  const std::vector<std::string> raw = {"say \"hi\"\n\tdone\\", "naïve 😀 \u2028", std::string("\0 }{ ]", 6)};
  const freeform::Custom custom{.field = "code", .format = tool::FreeformText{}, .options = std::nullopt};
  const std::map<std::string, freeform::Custom> customs{{"run", custom}};
  for (const auto &text : raw) {
    std::string fragments = freeform::streamStart(custom);
    for (const auto &chunk : codePoints(text)) fragments += freeform::streamDelta(chunk);
    const auto started = tool_stream::start(tool_stream::empty<std::string>(), std::string("ctc_1"),
                                           pending("call_1", "run", fragments));
    const auto closed = freeform::close(started, std::vector<std::string>{"ctc_1"}, customs, "openai", text);
    REQUIRE(closed.events.size() == 1);
    REQUIRE(std::get<schema::ToolInputDelta>(closed.events[0]).text == "\"}");
    REQUIRE(Json::parse(closed.tools.at("ctc_1").input) == Json{{"code", text}});
  }
}

TEST_CASE("takes the final input when it disagrees with the streamed one", "[openai-freeform]") {
  const freeform::Custom custom{.field = "code", .format = tool::FreeformText{}, .options = std::nullopt};
  const std::map<std::string, freeform::Custom> customs{{"run", custom}};
  const auto tools = tool_stream::start(tool_stream::empty<std::string>(), std::string("ctc_1"),
                                       pending("call_1", "run", freeform::streamStart(custom, "partial")));
  const auto closed = freeform::close(
      tools, std::vector<std::string>{"ctc_1", "missing"}, customs, "openai", std::string("different"));
  REQUIRE(closed.events.empty());
  REQUIRE(Json::parse(closed.tools.at("ctc_1").input) == Json{{"code", "different"}});
  const auto appended = freeform::close(tools, std::vector<std::string>{"ctc_1"}, customs, "openai");
  size_t deltas = 0;
  for (const auto &event : appended.events)
    if (std::holds_alternative<schema::ToolInputDelta>(event)) deltas += 1;
  REQUIRE(deltas == 1);
}

TEST_CASE("keeps an item id only while the call type is unchanged", "[openai-freeform]") {
  const std::optional<Json> customCall = Json{{"openai", freeform::metadata("ctc_1", true)}};
  const std::optional<Json> functionCall = Json{{"openai", freeform::metadata("fc_1", false)}};
  REQUIRE(freeform::keepsItemID(customCall, "openai", true));
  REQUIRE(!freeform::keepsItemID(customCall, "openai", false));
  REQUIRE(freeform::keepsItemID(functionCall, "openai", false));
  REQUIRE(!freeform::keepsItemID(functionCall, "openai", true));
  REQUIRE(freeform::keepsItemID(std::nullopt, "openai", false));
}

namespace {

Json schemaWith(const Json &properties, const std::vector<std::string> &required = {"code"}) {
  return Json{{"type", "object"},
              {"properties", [&] {
                 Json out = Json{{"code", {{"type", "string"}}}};
                 for (const auto &[name, value] : properties.items()) out[name] = value;
                 return out;
               }()},
              {"required", required}};
}

}  // namespace

TEST_CASE("sends an order-free grammar and a description built from the schema", "[openai-freeform]") {
  const Json executeSchema =
      schemaWith(Json{{"timeout", {{"type", "integer"}, {"exclusiveMinimum", 0}, {"description", "How long to wait."}}},
                      {"background", {{"type", "boolean"}}}});
  const auto options = resolve(makeTool(tool::FreeformText{.field = std::string("code")}, executeSchema));
  REQUIRE(options.has_value());
  // The port's JSON objects order keys, so `background` comes before `timeout`.
  REQUIRE(options->options->grammar == std::optional<std::string>(std::string(
      R"X(start: ff_line ff_body | ff_plain
ff_line: "// @options:" " *" "{" " *" ff_pair (" *" "," " *" ff_pair)* " *" "}" "\n"
ff_pair: "\"background\"" " *" ":" " *" ("true" | "false") | "\"timeout\"" " *" ":" " *" /[1-9][0-9]*/
ff_body: /[\s\S]+/
ff_plain: /(?:[^\/]|\/[^\/]|\/\/[^ ]|\/\/ [^@]|\/\/ @[^o]|\/\/ @o[^p]|\/\/ @op[^t]|\/\/ @opt[^i]|\/\/ @opti[^o]|\/\/ @optio[^n]|\/\/ @option[^s]|\/\/ @options[^:])[\s\S]*|\/|\/\/|\/\/ |\/\/ @|\/\/ @o|\/\/ @op|\/\/ @opt|\/\/ @opti|\/\/ @optio|\/\/ @option|\/\/ @options/)X")));
  REQUIRE(freeform::description(makeTool(), *options) ==
          std::string("Run code\n\n"
                      "To set the parameters below, start with a `// @options:` line holding a JSON object of them, "
                      "then write `code` from the next line. Leave the line out to use the defaults.\n"
                      "- `background` (boolean)\n"
                      "- `timeout` (integer): How long to wait.\n"
                      "For example:\n"
                      "// @options: {\"background\": true}\n"
                      "<code>"));
}

TEST_CASE("reads keys in any order, with spaces, and replays the line as written", "[openai-freeform]") {
  const Json executeSchema =
      schemaWith(Json{{"timeout", {{"type", "integer"}, {"exclusiveMinimum", 0}}}, {"background", {{"type", "boolean"}}}});
  const auto options = resolve(makeTool(tool::FreeformText{.field = std::string("code")}, executeSchema));
  REQUIRE(options.has_value());
  struct Case {
    std::string raw;
    Json input;
  };
  const std::vector<Case> cases = {
      {"// @options: {\"timeout\":5000}\nawait build()", Json{{"code", "await build()"}, {"timeout", 5000}}},
      {"// @options: { \"timeout\": 1, \"background\": true }\nx",
       Json{{"code", "x"}, {"timeout", 1}, {"background", true}}},
      {"// @options:{\"background\" :false,\"timeout\":2}\r\nx",
       Json{{"code", "x"}, {"timeout", 2}, {"background", false}}},
      {"await build()", Json{{"code", "await build()"}}},
  };
  for (const auto &test : cases) {
    const auto result = freeform::parse(*options, test.raw);
    const auto end = test.raw.find('\n');
    const std::optional<std::string> header =
        test.raw.rfind("//", 0) == 0 ? std::optional<std::string>(test.raw.substr(0, end)) : std::nullopt;
    REQUIRE(Json::parse(result.input) == test.input);
    REQUIRE(result.header == header);
    REQUIRE(freeform::toRaw(*options, test.input, header ? std::optional<Json>(*header) : std::nullopt) == test.raw);
  }
}

TEST_CASE("writes a fresh line when the input no longer matches the saved one, or there is none", "[openai-freeform]") {
  const Json executeSchema =
      schemaWith(Json{{"timeout", {{"type", "integer"}, {"exclusiveMinimum", 0}}}, {"background", {{"type", "boolean"}}}});
  const auto options = resolve(makeTool(tool::FreeformText{.field = std::string("code")}, executeSchema));
  REQUIRE(options.has_value());
  const std::optional<Json> header = std::string("// @options: { \"background\": true }");
  // Fields keep the port's canonical (sorted) order.
  REQUIRE(freeform::toRaw(*options, Json{{"code", "x"}, {"background", true}, {"timeout", 9}}, header) ==
          "// @options: {\"background\":true,\"timeout\":9}\nx");
  REQUIRE(freeform::toRaw(*options, Json{{"code", "x"}, {"background", true}}) ==
          "// @options: {\"background\":true}\nx");
  REQUIRE(freeform::toRaw(*options, Json{{"code", "x"}}, header) == "x");
}

TEST_CASE("leaves a line that isn't a JSON object as raw text, so it fails as malformed JSON",
          "[openai-freeform]") {
  const Json executeSchema = schemaWith(Json{{"background", {{"type", "boolean"}}}});
  const auto options = resolve(makeTool(tool::FreeformText{.field = std::string("code")}, executeSchema));
  REQUIRE(options.has_value());
  REQUIRE(freeform::parse(*options, "// @options: {timeout: 1}\nx") ==
          freeform::Parsed{.input = "// @options: {timeout: 1}\nx", .header = std::nullopt});
  const auto parsed = freeform::parse(*options, "// @options: {\"timeout\":\"5\"}\nx");
  REQUIRE(Json::parse(parsed.input) == Json{{"code", "x"}, {"timeout", "5"}});
  REQUIRE(parsed.header == std::optional<std::string>("// @options: {\"timeout\":\"5\"}"));
  const auto plain = freeform::parse(*options, "// @options: {\"background\":true}");
  REQUIRE(Json::parse(plain.input) == Json{{"code", "// @options: {\"background\":true}"}});
  REQUIRE(!plain.header);
}

TEST_CASE("takes number, string and enum values", "[openai-freeform]") {
  const auto definition = resolve(makeTool(
      tool::FreeformText{.field = std::string("code")},
      schemaWith(Json{{"ratio", {{"type", "number"}}},
                      {"cwd", {{"type", "string"}}},
                      {"mode", {{"type", "string"}, {"enum", Json::array({"fast", "safe"})}}}})));
  REQUIRE(definition.has_value());
  const std::string &grammar = *definition->options->grammar;
  const auto ruleStart = grammar.find("ff_pair:");
  const auto ruleEnd = grammar.find('\n', ruleStart);
  REQUIRE(grammar.substr(ruleStart, ruleEnd - ruleStart) ==
          R"X(ff_pair: "\"cwd\"" " *" ":" " *" /"(?:[^"\\\x00-\x1f]|\\["\\\/bfnrt]|\\u[0-9a-fA-F]{4})*"/ | "\"mode\"" " *" ":" " *" ("\"fast\"" | "\"safe\"") | "\"ratio\"" " *" ":" " *" /-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?/)X");
  const auto parsed = freeform::parse(
      *definition, "// @options: {\"mode\": \"safe\", \"ratio\": 1.5e2, \"cwd\": \"C:\\\\src\"}\nls");
  const Json input = Json::parse(parsed.input);
  REQUIRE(input["code"] == Json("ls"));
  REQUIRE(input["mode"] == Json("safe"));
  REQUIRE(input["ratio"] == Json(150));
  REQUIRE(input["cwd"] == Json("C:\\src"));
}

TEST_CASE("requires the line when a parameter is required", "[openai-freeform]") {
  const auto definition = resolve(makeTool(
      tool::FreeformText{.field = std::string("code")},
      schemaWith(Json{{"path", {{"type", "string"}}}}, {"code", "path"})));
  REQUIRE(definition.has_value());
  const auto firstLine = definition->options->grammar->substr(0, definition->options->grammar->find('\n'));
  REQUIRE(firstLine == "start: ff_line ff_body");
  const auto parsed = freeform::parse(*definition, "// @options: {\"path\": \"a.ts\"}\nx");
  const Json input = Json::parse(parsed.input);
  REQUIRE(input["code"] == Json("x"));
  REQUIRE(input["path"] == Json("a.ts"));
}

TEST_CASE("composes a tool's own grammar as the body", "[openai-freeform]") {
  const Json executeSchema = schemaWith(Json{{"timeout", {{"type", "integer"}, {"exclusiveMinimum", 0}}},
                                             {"background", {{"type", "boolean"}}}});
  const std::string grammar = "start: patch LF\npatch: \"*** \" /(.+)/\n%import common.LF";
  const auto definition = resolve(makeTool(tool::FreeformLark{.grammar = grammar, .field = std::string("code")},
                                           executeSchema));
  REQUIRE(definition.has_value());
  std::vector<std::string> lines;
  std::string remaining = *definition->options->grammar;
  size_t start = 0;
  while (start <= remaining.size()) {
    const auto end = remaining.find('\n', start);
    lines.push_back(remaining.substr(start, end == std::string::npos ? std::string::npos : end - start));
    if (end == std::string::npos) break;
    start = end + 1;
  }
  REQUIRE(lines.at(0) == "start: ff_line fb_start | fb_start");
  REQUIRE(std::vector<std::string>(lines.end() - 3, lines.end()) ==
          std::vector<std::string>{"fb_start: patch LF", "patch: \"*** \" /(.+)/", "%import common.LF"});
}

TEST_CASE("parses the line without a grammar for a model that only takes text", "[openai-freeform]") {
  const Json executeSchema = schemaWith(Json{{"timeout", {{"type", "integer"}, {"exclusiveMinimum", 0}}},
                                             {"background", {{"type", "boolean"}}}});
  const auto definition = resolve(makeTool(tool::FreeformText{.field = std::string("code")}, executeSchema),
                                  {"text"});
  REQUIRE(definition.has_value());
  REQUIRE(!freeform::grammar(*definition).has_value());
  REQUIRE(definition->options->description ==
          resolve(makeTool(tool::FreeformText{.field = std::string("code")}, executeSchema))->options->description);
  const auto parsed = freeform::parse(*definition, "// @options: {\"background\": true}\nx");
  const Json input = Json::parse(parsed.input);
  REQUIRE(input["code"] == Json("x"));
  REQUIRE(input["background"] == Json(true));
  // Without Lark, only a raw text body can share the wire with the line.
  REQUIRE(!resolve(makeTool(tool::FreeformRegex{.pattern = "x", .field = std::string("code")}, executeSchema),
                   {"text", "regex"})
                .has_value());
}

TEST_CASE("stays a JSON tool when a parameter can't go on the line", "[openai-freeform]") {
  for (const auto &property : {Json{{"type", "object"}}, Json{{"type", Json::array({"string", "null"})}},
                               Json{{"enum", Json::array()}}}) {
    REQUIRE(!resolve(makeTool(tool::FreeformText{.field = std::string("code")},
                              schemaWith(Json{{"env", property}})))
                 .has_value());
  }
  REQUIRE(!resolve(makeTool(tool::FreeformText{.field = std::string("script")},
                            schemaWith(Json{{"timeout", {{"type", "integer"}, {"exclusiveMinimum", 0}}},
                                            {"background", {{"type", "boolean"}}}})))
               .has_value());
}

TEST_CASE("closes a streamed call with the parsed input and its line in the metadata", "[openai-freeform]") {
  const Json executeSchema = schemaWith(Json{{"background", {{"type", "boolean"}}}});
  const auto options = resolve(makeTool(tool::FreeformText{.field = std::string("code")}, executeSchema));
  REQUIRE(options.has_value());
  const std::string raw = "// @options: {\"background\": true}\nx";
  auto started = pending("call_1", "run", freeform::streamStart(*options, raw));
  started.native = Json{{"openai", {{"itemId", "ctc_1"}, {"custom", true}}}};
  const auto tools = tool_stream::start(tool_stream::empty<double>(), 0.0, started);
  const std::map<std::string, freeform::Custom> customs{{"run", *options}};
  const auto closed = freeform::close(tools, std::vector<double>{0.0}, customs, "openai");
  REQUIRE(closed.events.size() == 1);
  REQUIRE(std::get<schema::ToolInputDelta>(closed.events[0]).text == "\"}");
  REQUIRE(Json::parse(closed.tools.at(0.0).input) == Json{{"code", "x"}, {"background", true}});
  REQUIRE(closed.tools.at(0.0).native ==
          std::optional<Json>(Json{{"openai",
                                    {{"itemId", "ctc_1"}, {"custom", true}, {"header", "// @options: {\"background\": true}"}}}}));
}
