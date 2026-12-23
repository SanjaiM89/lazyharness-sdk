#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/model.hpp"
#include "ai/protocols/anthropic_messages.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "support/awaitable.hpp"

namespace {

namespace anthropic = lazycode::ai::protocols::anthropic_messages;
namespace api = lazycode::ai::api;
namespace model = lazycode::ai::model;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;

model::Model anthropicModel(std::string id = "claude-sonnet-4-5", std::string provider = "anthropic") {
  model::Model out;
  out.kind = api::Kind::language;
  out.id = std::move(id);
  out.provider = std::move(provider);
  out.language = model::LanguageFields{};
  return out;
}

text::RequestInput baseRequest(const model::Model &value = anthropicModel()) {
  text::RequestInput out;
  out.model = value;
  out.system = Json{{"type", "text"}, {"text", "You are concise."}, {"cache", {{"type", "ephemeral"}}}};
  out.prompt = Json("Say hello.");
  out.cache = schema::CachePolicy(std::string("none"));
  out.maxTokens = 20;
  out.temperature = 0;
  return out;
}

Json lower(const text::RequestInput &input) {
  const auto request = text::request(input);
  auto lowered = runAwaitable(anthropic::fromRequest(request));
  REQUIRE(lowered);
  return lowered.value();
}

schema::AIError lowerError(const text::RequestInput &input) {
  const auto request = text::request(input);
  auto lowered = runAwaitable(anthropic::fromRequest(request));
  REQUIRE(!lowered);
  return lowered.error();
}

schema::ToolDefinition definition(const std::string &name,
                                  const std::optional<schema::CacheHint> &cache = std::nullopt) {
  schema::ToolDefinition out;
  out.name = name;
  out.description = "Look things up";
  out.inputSchema = Json::parse(R"({"type": "object", "properties": {}})");
  out.cache = cache;
  return out;
}

schema::ToolResultPart toolResult(const std::string &id, const std::string &name, const Json &value) {
  schema::ToolResultPart out;
  out.id = id;
  out.name = name;
  out.result = schema::makeToolResultValue(value);
  return out;
}

}  // namespace

TEST_CASE("prepares Anthropic Messages target", "[anthropic-messages]") {
  const Json body = lower(baseRequest());
  REQUIRE(body == Json::parse(R"({
    "model": "claude-sonnet-4-5",
    "system": [{"type": "text", "text": "You are concise.", "cache_control": {"type": "ephemeral"}}],
    "messages": [{"role": "user", "content": [{"type": "text", "text": "Say hello."}]}],
    "stream": true,
    "max_tokens": 20,
    "temperature": 0
  })"));
}

TEST_CASE("omits empty system text while preserving whitespace", "[anthropic-messages]") {
  auto empty = baseRequest();
  empty.system = Json{{"type", "text"}, {"text", ""}};
  REQUIRE(!lower(empty).contains("system"));

  auto whitespace = baseRequest();
  whitespace.system = Json{{"type", "text"}, {"text", " "}};
  REQUIRE(lower(whitespace)["system"] == Json::parse(R"([{"type": "text", "text": " "}])"));
}

TEST_CASE("filters whitespace-only text and removes empty messages", "[anthropic-messages]") {
  text::RequestInput input;
  input.model = anthropicModel();
  input.messages = {
      schema::user(Json(" \n\t")),
      schema::user(Json::array()),
      schema::user(Json::array({Json{{"type", "text"}, {"text", ""}},
                                Json{{"type", "text"}, {"text", "  Keep this spacing.  "}},
                                Json{{"type", "text"}, {"text", " \n\t"}}})),
      schema::assistant(Json(" \n\t")),
      schema::assistant(Json::array()),
      schema::assistant(Json::array({Json{{"type", "reasoning"}, {"text", ""}}})),
      schema::assistant(Json::array(
          {Json{{"type", "text"}, {"text", ""}},
           Json{{"type", "reasoning"}, {"text", ""}, {"native", {{"anthropic", {{"signature", "sig_1"}}}}}}})),
  };
  const Json body = lower(input);
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": [{"type": "text", "text": "  Keep this spacing.  "}]},
    {"role": "assistant", "content": [{"type": "thinking", "thinking": "", "signature": "sig_1"}]}
  ])"));
}

TEST_CASE("lowers adaptive thinking settings with effort", "[anthropic-messages]") {
  auto input = baseRequest();
  input.native = Json{{"thinking", {{"type", "adaptive"}, {"display", "summarized"}}}, {"effort", "low"}};
  const Json body = lower(input);
  REQUIRE(body["thinking"] == Json::parse(R"({"type": "adaptive", "display": "summarized"})"));
  REQUIRE(body["output_config"] == Json::parse(R"({"effort": "low"})"));
}

TEST_CASE("normalizes enabled and disabled thinking settings", "[anthropic-messages]") {
  const auto thinking = [](const Json &native) {
    auto input = baseRequest();
    input.maxTokens = 4096;
    input.native = native;
    return lower(input)["thinking"];
  };
  REQUIRE(thinking(Json{{"thinking", {{"type", "enabled"}, {"budgetTokens", 1024}}}}) ==
          Json::parse(R"({"type": "enabled", "budget_tokens": 1024})"));
  REQUIRE(thinking(Json{{"thinking", {{"type", "enabled"}, {"budget_tokens", 2048}}}}) ==
          Json::parse(R"({"type": "enabled", "budget_tokens": 2048})"));
  REQUIRE(thinking(Json{{"thinking", {{"type", "disabled"}}}}) ==
          Json::parse(R"({"type": "disabled"})"));
}

TEST_CASE("fits the thinking budget to half the output limit", "[anthropic-messages]") {
  const auto budget = [](double maxTokens) {
    auto input = baseRequest();
    input.maxTokens = maxTokens;
    input.native = Json{{"thinking", {{"type", "enabled"}, {"budgetTokens", 31999}}}};
    return lower(input)["thinking"]["budget_tokens"].get<double>();
  };
  REQUIRE(budget(64000) == 31999);
  REQUIRE(budget(20000) == 10000);
  REQUIRE(budget(1500) == 1024);
}

TEST_CASE("rejects enabled thinking without a budget", "[anthropic-messages]") {
  auto input = baseRequest();
  input.native = Json{{"thinking", {{"type", "enabled"}}}};
  const auto error = lowerError(input);
  REQUIRE(std::holds_alternative<schema::InvalidRequest>(error.reason));
  REQUIRE(error.message().find("budgetTokens") != std::string::npos);
}

TEST_CASE("lowers passthrough provider options and accepts either key spelling",
          "[anthropic-messages]") {
  auto snake = baseRequest();
  snake.native = Json{
      {"service_tier", "auto"},
      {"metadata", {{"user_id", "user_1"}}},
      {"container", {{"id", "container_1"}}},
      {"inference_geo", "us"},
      {"cache_control", {{"type", "ephemeral"}, {"ttl", "1h"}}},
      {"output_config", {{"format", {{"type", "json_schema"}, {"schema", {{"type", "object"}}}}}}},
  };
  const Json body = lower(snake);
  REQUIRE(body["service_tier"] == Json("auto"));
  REQUIRE(body["metadata"] == Json::parse(R"({"user_id": "user_1"})"));
  REQUIRE(body["container"] == Json::parse(R"({"id": "container_1"})"));
  REQUIRE(body["inference_geo"] == Json("us"));
  REQUIRE(body["cache_control"] == Json::parse(R"({"type": "ephemeral", "ttl": "1h"})"));
  REQUIRE(body["output_config"] ==
          Json::parse(R"({"format": {"type": "json_schema", "schema": {"type": "object"}}})"));

  auto camel = baseRequest();
  camel.native = Json{
      {"serviceTier", "standard_only"},
      {"container", "container_2"},
      {"inferenceGeo", "eu"},
      {"cacheControl", {{"type", "ephemeral"}}},
      {"outputConfig", {{"effort", "low"}}},
  };
  const Json camelBody = lower(camel);
  REQUIRE(camelBody["service_tier"] == Json("standard_only"));
  REQUIRE(camelBody["container"] == Json("container_2"));
  REQUIRE(camelBody["inference_geo"] == Json("eu"));
  REQUIRE(camelBody["cache_control"] == Json::parse(R"({"type": "ephemeral"})"));
  REQUIRE(camelBody["output_config"] == Json::parse(R"({"effort": "low"})"));
}

TEST_CASE("rejects malformed known provider options", "[anthropic-messages]") {
  for (const Json &native :
       {Json{{"service_tier", 1}},
        Json{{"metadata", {{"user_id", 42}}}},
        Json{{"cache_control", {{"type", "ephemeral"}, {"ttl", "future-ttl"}}}},
        Json{{"output_config", {{"format", {{"type", "text"}}}}}},
        Json{{"thinking", {{"type", "automatic"}}}}}) {
    auto input = baseRequest();
    input.native = native;
    REQUIRE(std::holds_alternative<schema::InvalidRequest>(lowerError(input).reason));
  }
  // Unknown keys are ignored by the options and merged as written by the route.
  auto input = baseRequest();
  input.native = Json{{"unknownOption", true}};
  REQUIRE(lower(input) == lower(baseRequest()));
}

TEST_CASE("prepares tool call and tool result messages", "[anthropic-messages]") {
  text::RequestInput input;
  input.model = anthropicModel();
  input.messages = {
      schema::user(Json("What is the weather?")),
      schema::assistant(Json::array({Json{{"type", "tool-call"},
                                          {"id", "call_1"},
                                          {"name", "lookup"},
                                          {"input", {{"query", "weather"}}}}})),
      schema::tool({toolResult("call_1", "lookup", Json{{"forecast", "sunny"}})}),
  };
  const Json body = lower(input);
  REQUIRE(body == Json::parse(R"({
    "model": "claude-sonnet-4-5",
    "messages": [
      {"role": "user", "content": [{"type": "text", "text": "What is the weather?"}]},
      {"role": "assistant", "content": [
        {"type": "tool_use", "id": "call_1", "name": "lookup", "input": {"query": "weather"}}]},
      {"role": "user", "content": [
        {"type": "tool_result", "tool_use_id": "call_1", "content": "{\"forecast\":\"sunny\"}"}]}
    ],
    "stream": true,
    "max_tokens": 32000
  })"));
}

TEST_CASE("scrubs outbound tool call IDs without truncating them", "[anthropic-messages]") {
  const std::string id = "functions.lookup:1|" + std::string(64, 'x');
  const std::string scrubbed = "functions_lookup_1_" + std::string(64, 'x');
  text::RequestInput input;
  input.model = anthropicModel();
  input.messages = {
      schema::assistant(Json::array(
          {Json{{"type", "tool-call"}, {"id", id}, {"name", "lookup"}, {"input", Json::object()}}})),
      schema::tool({toolResult(id, "lookup", Json("done"))}),
  };
  const Json body = lower(input);
  REQUIRE(body["messages"][0]["content"][0]["id"] == Json(scrubbed));
  REQUIRE(body["messages"][1]["content"][0]["tool_use_id"] == Json(scrubbed));
}

TEST_CASE("batches parallel tool results into one Anthropic user message", "[anthropic-messages]") {
  text::RequestInput input;
  input.model = anthropicModel();
  input.messages = {
      schema::user(Json("Check both cities.")),
      schema::assistant(Json::array(
          {Json{{"type", "text"}, {"text", "I'll check both."}},
           Json{{"type", "tool-call"}, {"id", "call_paris"}, {"name", "weather"}, {"input", {{"city", "Paris"}}}},
           Json{{"type", "tool-call"}, {"id", "call_london"}, {"name", "weather"}, {"input", {{"city", "London"}}}}})),
      schema::tool({toolResult("call_paris", "weather", Json{{"temperature", 22}})}),
      schema::tool({toolResult("call_london", "weather", Json{{"temperature", 18}})}),
  };
  const Json body = lower(input);
  REQUIRE(body["messages"].size() == 3);
  REQUIRE(body["messages"][2] == Json::parse(R"({
    "role": "user",
    "content": [
      {"type": "tool_result", "tool_use_id": "call_paris", "content": "{\"temperature\":22}"},
      {"type": "tool_result", "tool_use_id": "call_london", "content": "{\"temperature\":18}"}
    ]
  })"));
}

TEST_CASE("keeps tools and sends tool_choice none", "[anthropic-messages]") {
  text::RequestInput input;
  input.model = anthropicModel();
  input.tools = {schema::ToolEntry(definition("lookup"))};
  input.toolChoice = std::string("none");
  input.messages = {schema::user(Json("What is the weather?"))};
  const Json body = lower(input);
  REQUIRE(body["tools"] == Json::parse(R"([
    {"name": "lookup", "description": "Look things up",
     "input_schema": {"type": "object", "properties": {}}}
  ])"));
  REQUIRE(body["tool_choice"] == Json::parse(R"({"type": "none"})"));
}

TEST_CASE("spends cache breakpoints on tools before system before messages",
          "[anthropic-messages]") {
  const schema::CacheHint hint{.type = "ephemeral"};
  auto input = baseRequest();
  input.tools = {schema::ToolEntry(definition("t1", hint)), schema::ToolEntry(definition("t2", hint)),
                 schema::ToolEntry(definition("t3", hint))};
  input.system = Json::array(
      {Json{{"type", "text"}, {"text", "One"}, {"cache", {{"type", "ephemeral"}}}},
       Json{{"type", "text"}, {"text", "Two"}, {"cache", {{"type", "ephemeral"}}}}});
  input.prompt = Json::array(
      {Json{{"type", "text"}, {"text", "First"}, {"cache", {{"type", "ephemeral"}}}},
       Json{{"type", "text"}, {"text", "Second"}, {"cache", {{"type", "ephemeral"}}}}});
  const Json body = lower(input);
  // Tools spend the budget first: all three keep their marker...
  REQUIRE(body["tools"][0].contains("cache_control"));
  REQUIRE(body["tools"][1].contains("cache_control"));
  REQUIRE(body["tools"][2].contains("cache_control"));
  // ...then system's first part takes the last one.
  REQUIRE(body["system"][0].contains("cache_control"));
  REQUIRE(!body["system"][1].contains("cache_control"));
  REQUIRE(!body["messages"][0]["content"][0].contains("cache_control"));
  REQUIRE(!body["messages"][0]["content"][1].contains("cache_control"));
}

