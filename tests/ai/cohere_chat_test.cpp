#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/media.hpp"
#include "ai/model.hpp"
#include "ai/protocols/cohere_chat.hpp"
#include "ai/route/client.hpp"
#include "ai/route/request.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "support/awaitable.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace cohere = lazycode::ai::protocols::cohere_chat;
namespace media = lazycode::ai::media;
namespace model = lazycode::ai::model;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;
namespace tool = lazycode::schema::tool;

using Json = lazycode::schema::Json;

model::Model cohereModel(const std::string &id) {
  model::Model out;
  out.kind = api::Kind::language;
  out.id = id;
  out.provider = "cohere";
  out.language = model::LanguageFields{.api = cohere::api()};
  return out;
}

text::RequestInput input(const std::string &id) {
  text::RequestInput out;
  out.model = cohereModel(id);
  out.prompt = Json("Say hello.");
  return out;
}

Json compileBody(const lazycode::ai::route::Request &request) {
  const auto compiled = runAwaitable(client::compileRequest(request));
  REQUIRE(compiled);
  REQUIRE(compiled.value().body.has_value());
  return *compiled.value().body;
}

schema::AIError compileError(const lazycode::ai::route::Request &request) {
  const auto compiled = runAwaitable(client::compileRequest(request));
  REQUIRE(!compiled);
  return compiled.error();
}

schema::ToolEntry definition(const std::string &name) {
  schema::ToolDefinition out;
  out.name = name;
  out.description = "Look up a city";
  out.inputSchema = Json::parse(R"({"type": "object", "properties": {}})");
  return out;
}

}  // namespace

TEST_CASE("Cohere lowers native history, thinking, tools, and sampling", "[cohere-chat]") {
  schema::ToolCallPart call{.id = "lookup-1", .name = "lookup", .input = Json{{"city", "Paris"}}};
  schema::ToolResultPart result{.id = "lookup-1", .name = "lookup",
                                .result = schema::defaultToolResultValue(Json{{"sunny", true}})};

  auto request_input = input("command-a-reasoning-08-2025");
  request_input.prompt.reset();
  request_input.system = Json::parse(
      R"([{"type": "text", "text": "Be concise.\nKeep this newline."}, {"type": "text", "text": "Second instructions."}])");
  request_input.messages = {
      schema::user("Lookup Paris"),
      schema::makeAssistant(Json::array({lazycode::schema::encode(call)})),
      schema::makeTool({result}),
  };
  request_input.tools.push_back(text::ToolInput(definition("lookup")));
  request_input.toolChoice = std::string("required");
  request_input.native = schema::NativeOptions{{"thinking", {{"tokenBudget", 128}}}};
  request_input.maxTokens = 2048;
  request_input.topP = 0.9;
  request_input.topK = 10;

  const Json body = compileBody(text::request(request_input));
  REQUIRE(body["model"] == Json("command-a-reasoning-08-2025"));
  REQUIRE(body["stream"] == Json(true));
  REQUIRE(body["p"] == Json(0.9));
  REQUIRE(body["k"] == Json(10));
  REQUIRE(body["max_tokens"] == Json(2048));
  REQUIRE(body["thinking"] == Json::parse(R"({"type": "enabled", "token_budget": 128})"));
  REQUIRE(body["tool_choice"] == Json("REQUIRED"));
  REQUIRE(body["messages"][0] == Json::parse(R"({
    "role": "system",
    "content": [
      {"type": "text", "text": "Be concise.\nKeep this newline."},
      {"type": "text", "text": "Second instructions."}
    ]
  })"));
  REQUIRE(body["messages"][1] ==
          Json::parse(R"({"role": "user", "content": [{"type": "text", "text": "Lookup Paris"}]})"));
  REQUIRE(body["messages"][2] == Json::parse(R"({
    "role": "assistant",
    "tool_calls": [{"id": "lookup-1", "type": "function",
                    "function": {"name": "lookup", "arguments": "{\"city\":\"Paris\"}"}}]
  })"));
  REQUIRE(body["messages"][3] ==
          Json::parse(R"({"role": "tool", "tool_call_id": "lookup-1", "content": "{\"sunny\":true}"})"));
}

TEST_CASE("Cohere keeps images and text in their original tool results", "[cohere-chat]") {
  schema::ToolResultPart first{
      .id = "first",
      .name = "read",
      .result = schema::ToolResultValue(schema::ToolResultContent{
          std::vector<tool::Content>{tool::TextContent{"Before"},
                                     tool::FileContent{"data:image/png;base64,AQID", "image/png", std::nullopt},
                                     tool::TextContent{"After"}}})};
  schema::ToolResultPart second{
      .id = "second",
      .name = "read",
      .result = schema::ToolResultValue(schema::ToolResultContent{
          std::vector<tool::Content>{tool::FileContent{"https://example.com/second.jpg", "image/jpeg",
                                                      std::nullopt}}})};

  auto request_input = input("command-a-plus-05-2026");
  request_input.prompt.reset();
  request_input.messages = {schema::makeTool({first}), schema::makeTool({second})};

  const Json body = compileBody(text::request(request_input));
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "tool", "tool_call_id": "first", "content": [
      {"type": "text", "text": "Before"},
      {"type": "image_url", "image_url": {"url": "data:image/png;base64,AQID"}},
      {"type": "text", "text": "After"}
    ]},
    {"role": "tool", "tool_call_id": "second", "content": [
      {"type": "image_url", "image_url": {"url": "https://example.com/second.jpg"}}
    ]}
  ])"));
}

TEST_CASE("Cohere rejects unsupported media instead of silently dropping it", "[cohere-chat]") {
  auto request_input = input("command-a-03-2025");
  request_input.prompt.reset();
  request_input.messages = {
      text::MessageInput(schema::makeUser(Json::array({lazycode::schema::encode(
          schema::MediaPart{media::base64("Zm9v", "audio/wav")})})))};
  const auto error = compileError(text::request(request_input));
  REQUIRE(std::holds_alternative<schema::InvalidRequest>(error.reason));

  schema::ToolResultPart audio{
      .id = "audio",
      .name = "read",
      .result = schema::ToolResultValue(schema::ToolResultContent{
          std::vector<tool::Content>{
              tool::FileContent{"data:audio/wav;base64,Zm9v", "audio/wav", std::nullopt}}})};
  auto tool_input = input("command-a-plus-05-2026");
  tool_input.prompt.reset();
  tool_input.messages = {text::MessageInput(schema::makeTool({audio}))};
  const auto failure = compileError(text::request(tool_input));
  REQUIRE(std::holds_alternative<schema::InvalidRequest>(failure.reason));
  REQUIRE(failure.message().find("audio/wav") != std::string::npos);
}

TEST_CASE("Cohere thinking budgets must be positive integers", "[cohere-chat]") {
  auto request_input = input("command-a-reasoning-08-2025");
  request_input.native = schema::NativeOptions{{"thinking", {{"tokenBudget", 0}}}};
  const auto error = compileError(text::request(request_input));
  REQUIRE(std::holds_alternative<schema::InvalidRequest>(error.reason));
}

TEST_CASE("Cohere fits thinking budgets under the output limit", "[cohere-chat]") {
  auto request_input = input("command-a-reasoning-08-2025");
  request_input.native = schema::NativeOptions{{"thinking", {{"tokenBudget", 31999}}}};
  request_input.maxTokens = 4096;
  const Json body = compileBody(text::request(request_input));
  REQUIRE(body["thinking"] == Json::parse(R"({"type": "enabled", "token_budget": 2048})"));
}
