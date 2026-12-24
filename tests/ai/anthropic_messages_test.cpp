#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <cstdio>
#include <string>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/model.hpp"
#include "ai/protocols/anthropic_messages.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/client.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "support/awaitable.hpp"

namespace {

namespace anthropic = lazycode::ai::protocols::anthropic_messages;
namespace api = lazycode::ai::api;
namespace model = lazycode::ai::model;
namespace media = lazycode::ai::media;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;

model::Model anthropicModel(std::string id = "claude-sonnet-4-5", std::string provider = "anthropic") {
  model::Model out;
  out.kind = api::Kind::language;
  out.id = std::move(id);
  out.provider = std::move(provider);
  api::LanguageApi value = anthropic::api();
  value.host.baseURL = api::BaseURL(std::string("https://api.anthropic.test/v1/"));
  value.auth = lazycode::ai::route::auth::header("x-api-key", "test");
  value.host.metadataKey = "anthropic";
  out.language = model::LanguageFields{.api = std::move(value)};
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

Json compileBody(const text::RequestInput &input) {
  const auto request = text::request(input);
  auto compiled = runAwaitable(lazycode::ai::route::client::compile(request));
  REQUIRE(compiled);
  REQUIRE(compiled.value().body.has_value());
  return *compiled.value().body;
}

schema::AIError compileError(const text::RequestInput &input) {
  const auto request = text::request(input);
  auto compiled = runAwaitable(lazycode::ai::route::client::compile(request));
  REQUIRE(!compiled);
  return compiled.error();
}

text::RequestInput messagesRequest(const model::Model &value, std::vector<text::MessageInput> messages) {
  text::RequestInput out;
  out.model = value;
  out.cache = schema::CachePolicy(std::string("none"));
  out.messages = std::move(messages);
  return out;
}

schema::Message assistantWith(const Json &contentParts) {
  return schema::assistant(contentParts);
}

schema::Message toolMessage(const std::string &id, const std::string &name, const Json &value) {
  schema::ToolResultPart part;
  part.id = id;
  part.name = name;
  part.result = schema::makeToolResultValue(value);
  return schema::makeTool(std::vector<schema::ToolResultPart>{part});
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

TEST_CASE("spends breakpoint budget on tools before system before messages",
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


namespace {

using Events = std::vector<schema::StreamEvent>;

Json frame(const std::string &text) {
  auto decoded = anthropic::decodeEvent(text);
  REQUIRE(decoded);
  return decoded.value();
}

Json parserState(const model::Model &value = anthropicModel()) {
  return anthropic::initialState(text::request(baseRequest(value)));
}

Events stepEvents(Json &state, const Json &event) {
  auto result = runAwaitable(anthropic::step(state, event));
  REQUIRE(result);
  state = result.value().first;
  return result.value().second;
}

Events drive(Json &state, std::initializer_list<Json> events) {
  Events out;
  for (const auto &event : events)
    for (auto &produced : stepEvents(state, event)) out.push_back(std::move(produced));
  return out;
}

template <class T>
std::vector<T> ofType(const Events &events) {
  std::vector<T> out;
  for (const auto &event : events)
    if (const auto *value = std::get_if<T>(&event)) out.push_back(*value);
  return out;
}

std::string joinedText(const Events &events) {
  std::string out;
  for (const auto &event : events)
    if (const auto *delta = std::get_if<schema::TextDelta>(&event)) out += delta->text;
  return out;
}

std::string joinedReasoning(const Events &events) {
  std::string out;
  for (const auto &event : events)
    if (const auto *delta = std::get_if<schema::ReasoningDelta>(&event)) out += delta->text;
  return out;
}

}  // namespace

TEST_CASE("parses text, reasoning, and usage stream fixtures", "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5, "cache_read_input_tokens": 1}}})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "text", "text": ""}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "text_delta", "text": "Hello"}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "text_delta", "text": "!"}})"),
      frame(R"({"type": "content_block_stop", "index": 0})"),
      frame(R"({"type": "content_block_start", "index": 1, "content_block": {"type": "thinking", "thinking": ""}})"),
      frame(R"({"type": "content_block_delta", "index": 1, "delta": {"type": "thinking_delta", "thinking": "thinking"}})"),
      frame(R"({"type": "content_block_delta", "index": 1, "delta": {"type": "signature_delta", "signature": "sig_1"}})"),
      frame(R"({"type": "content_block_stop", "index": 1})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "end_turn", "stop_sequence": "\n\nHuman:"}, "usage": {"output_tokens": 2}})"),
      frame(R"({"type": "message_stop"})"),
  });
  REQUIRE(joinedText(events) == "Hello!");
  REQUIRE(joinedReasoning(events) == "thinking");
  const auto ends = ofType<schema::ReasoningEnd>(events);
  REQUIRE(ends.size() == 1);
  REQUIRE(ends[0].native == std::optional<schema::NativeMetadata>(Json{{"anthropic", {{"signature", "sig_1"}}}}));
  for (const auto &delta : ofType<schema::ReasoningDelta>(events)) REQUIRE(!delta.text.empty());
  const auto finishes = ofType<schema::Finish>(events);
  REQUIRE(finishes.size() == 1);
  REQUIRE(finishes.back().reason == schema::FinishReason::stop);
  REQUIRE(finishes.back().raw == std::optional<std::string>("end_turn"));
  REQUIRE(finishes.back().native ==
          std::optional<schema::NativeMetadata>(Json{{"anthropic", {{"stopSequence", "\n\nHuman:"}}}}));
  REQUIRE(finishes.back().usage.has_value());
  REQUIRE(finishes.back().usage->inputTokens == std::optional<double>(6));
  REQUIRE(finishes.back().usage->outputTokens == std::optional<double>(2));
  REQUIRE(finishes.back().usage->nonCachedInputTokens == std::optional<double>(5));
  REQUIRE(finishes.back().usage->cacheReadInputTokens == std::optional<double>(1));
  REQUIRE(finishes.back().usage->totalTokens == std::optional<double>(8));
}

TEST_CASE("preserves terminal state across usage-only message deltas", "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "end_turn", "stop_sequence": "X"}, "usage": {"output_tokens": 8}})"),
      frame(R"({"type": "message_delta", "delta": {}, "usage": {"output_tokens": 10}})"),
      frame(R"({"type": "message_stop"})"),
  });
  const auto finishes = ofType<schema::Finish>(events);
  REQUIRE(finishes.size() == 1);
  REQUIRE(finishes[0].reason == schema::FinishReason::stop);
  REQUIRE(finishes[0].raw == std::optional<std::string>("end_turn"));
  REQUIRE(finishes[0].native ==
          std::optional<schema::NativeMetadata>(Json{{"anthropic", {{"stopSequence", "X"}}}}));
  REQUIRE(finishes[0].usage->inputTokens == std::optional<double>(5));
  REQUIRE(finishes[0].usage->outputTokens == std::optional<double>(10));
  REQUIRE(finishes[0].usage->totalTokens == std::optional<double>(15));
}

TEST_CASE("ignores unknown named SSE events", "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "proxy.stats", "detail": 1})"),
      frame(R"({"type": "ping"})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "text", "text": ""}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "text_delta", "text": "Hello"}})"),
      frame(R"({"type": "content_block_stop", "index": 0})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "end_turn"}, "usage": {"output_tokens": 1}})"),
      frame(R"({"type": "message_stop"})"),
  });
  REQUIRE(joinedText(events) == "Hello");
  const auto finishes = ofType<schema::Finish>(events);
  REQUIRE(finishes.size() == 1);
  REQUIRE(finishes[0].reason == schema::FinishReason::stop);
  REQUIRE(finishes[0].raw == std::optional<std::string>("end_turn"));
}

TEST_CASE("ignores untyped stream frames but reads untyped error envelopes as errors",
          "[anthropic-messages]") {
  Json state = parserState();
  REQUIRE(stepEvents(state, frame("{}")).empty());
  REQUIRE(stepEvents(state, frame(R"({"gateway": "keep-alive"})")).empty());
  auto result = runAwaitable(anthropic::step(
      state, frame(R"({"error": {"type": "overloaded_error", "message": "Overloaded"}})")));
  REQUIRE(!result);
  REQUIRE(std::holds_alternative<schema::Provider>(result.error().reason));
  REQUIRE(result.error().message() == "overloaded_error: Overloaded");
}

TEST_CASE("ignores unknown content block and delta variants", "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "future_event", "content_block": 42, "delta": 42})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "future_block", "text": 42}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"text": "ignored"}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "future_delta", "text": 42}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "text_delta", "text": "hidden"}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "thinking_delta", "thinking": "hidden"}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "signature_delta", "signature": "hidden"}})"),
      frame(R"({"type": "content_block_stop", "index": 0})"),
      frame(R"({"type": "content_block_start", "index": 1, "content_block": {"type": "text", "text": ""}})"),
      frame(R"({"type": "content_block_delta", "index": 1, "delta": {"type": "text_delta", "text": "Hello"}})"),
      frame(R"({"type": "content_block_stop", "index": 1})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "end_turn"}, "usage": {"output_tokens": 1}})"),
      frame(R"({"type": "message_stop"})"),
  });
  REQUIRE(joinedText(events) == "Hello");
  REQUIRE(joinedReasoning(events).empty());
  const auto finishes = ofType<schema::Finish>(events);
  REQUIRE(finishes.size() == 1);
  REQUIRE(finishes[0].reason == schema::FinishReason::stop);
  REQUIRE(finishes[0].raw == std::optional<std::string>("end_turn"));
}

TEST_CASE("rejects malformed recognized content block variants", "[anthropic-messages]") {
  Json state = parserState();
  auto result = runAwaitable(anthropic::step(
      state, frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "text", "text": 42}})")));
  REQUIRE(!result);
  REQUIRE(std::holds_alternative<schema::InvalidOutput>(result.error().reason));
  REQUIRE(result.error().message() == "Invalid anthropic/messages stream event");
}

TEST_CASE("rejects malformed recognized content delta variants", "[anthropic-messages]") {
  Json state = parserState();
  auto result = runAwaitable(anthropic::step(
      state, frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "text_delta", "text": 42}})")));
  REQUIRE(!result);
  REQUIRE(std::holds_alternative<schema::InvalidOutput>(result.error().reason));
  REQUIRE(result.error().message() == "Invalid anthropic/messages stream event");
}

TEST_CASE("rejects malformed payloads on unrelated stream events", "[anthropic-messages]") {
  for (const char *text : {
           R"({"type": "message_start", "message": {"usage": {"input_tokens": 1}}, "delta": 42})",
           R"({"type": "content_block_start", "index": 0})",
           R"({"type": "content_block_delta", "index": 0})",
           R"({"type": "content_block_stop", "index": 0, "content_block": {"type": "text", "text": 42}})",
           R"({"type": "message_delta"})",
           R"({"type": "message_delta", "delta": {"stop_reason": 42}})",
           R"({"type": "message_stop", "delta": {"text": 42}})",
           R"({"type": "error", "error": {"type": "overloaded_error", "message": "busy"}, "content_block": 42})",
       }) {
    Json state = parserState();
    auto result = runAwaitable(anthropic::step(state, frame(text)));
    REQUIRE(!result);
    REQUIRE(std::holds_alternative<schema::InvalidOutput>(result.error().reason));
    REQUIRE(result.error().message() == "Invalid anthropic/messages stream event");
  }
}

TEST_CASE("maps nullable input tokens and preserves unknown Anthropic usage fields",
          "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {
        "input_tokens": 5, "cache_read_input_tokens": 2, "service_tier": "standard",
        "cache_creation": {"ephemeral_5m_input_tokens": 1},
        "server_tool_use": {"web_search_requests": 1, "start_counter": 2},
        "output_tokens_details": {"thinking_tokens": 3, "start_detail": "preserved"}}}})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "end_turn"}, "usage": {
        "input_tokens": null, "output_tokens": 8,
        "server_tool_use": {"web_search_requests": 2, "terminal_counter": 3},
        "output_tokens_details": {"terminal_detail": "preserved"},
        "future_terminal": {"requests": 4}}})"),
      frame(R"({"type": "message_stop"})"),
  });
  const auto finishes = ofType<schema::Finish>(events);
  REQUIRE(finishes.size() == 1);
  const auto &usage = finishes[0].usage;
  REQUIRE(usage.has_value());
  REQUIRE(usage->inputTokens == std::optional<double>(7));
  REQUIRE(usage->outputTokens == std::optional<double>(8));
  REQUIRE(usage->reasoningTokens == std::optional<double>(3));
  REQUIRE(usage->totalTokens == std::optional<double>(15));
  const Json native = usage->native.value_or(Json())["anthropic"];
  REQUIRE(native["input_tokens"].is_null());
  REQUIRE(native["cache_read_input_tokens"] == Json(2));
  REQUIRE(native["service_tier"] == Json("standard"));
  REQUIRE(native["server_tool_use"] ==
          Json::parse(R"({"web_search_requests": 2, "start_counter": 2, "terminal_counter": 3})"));
  REQUIRE(native["output_tokens_details"] ==
          Json::parse(R"({"thinking_tokens": 3, "start_detail": "preserved", "terminal_detail": "preserved"})"));
  REQUIRE(native["future_terminal"] == Json::parse(R"({"requests": 4})"));
}

TEST_CASE("round-trips omitted thinking carried only by a signature delta", "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "thinking", "thinking": "", "signature": ""}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "signature_delta", "signature": "sig_1"}})"),
      frame(R"({"type": "content_block_stop", "index": 0})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "end_turn"}, "usage": {"output_tokens": 1}})"),
      frame(R"({"type": "message_stop"})"),
  });
  const auto ends = ofType<schema::ReasoningEnd>(events);
  REQUIRE(ends.size() == 1);
  REQUIRE(ends[0].native == std::optional<schema::NativeMetadata>(Json{{"anthropic", {{"signature", "sig_1"}}}}));

  text::RequestInput replay;
  replay.model = anthropicModel();
  replay.messages = {schema::assistant(Json::array(
      {Json{{"type", "reasoning"}, {"text", ""}, {"native", {{"anthropic", {{"signature", "sig_1"}}}}}}}))};
  REQUIRE(lower(replay)["messages"] == Json::parse(
      R"([{"role": "assistant", "content": [{"type": "thinking", "thinking": "", "signature": "sig_1"}]}])"));
}

TEST_CASE("retains a thinking signature supplied in content_block_start", "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "thinking", "thinking": "", "signature": "sig_1"}})"),
      frame(R"({"type": "content_block_stop", "index": 0})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "end_turn"}, "usage": {"output_tokens": 1}})"),
      frame(R"({"type": "message_stop"})"),
  });
  const auto ends = ofType<schema::ReasoningEnd>(events);
  REQUIRE(ends.size() == 1);
  REQUIRE(ends[0].native == std::optional<schema::NativeMetadata>(Json{{"anthropic", {{"signature", "sig_1"}}}}));
}

TEST_CASE("preserves a reasoning signature when message_stop closes the block", "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "thinking", "thinking": ""}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "thinking_delta", "thinking": "think"}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "signature_delta", "signature": "sig_1"}})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "end_turn"}, "usage": {"output_tokens": 1}})"),
      frame(R"({"type": "message_stop"})"),
  });
  const auto ends = ofType<schema::ReasoningEnd>(events);
  REQUIRE(ends.size() == 1);
  REQUIRE(ends[0].native == std::optional<schema::NativeMetadata>(Json{{"anthropic", {{"signature", "sig_1"}}}}));
}

TEST_CASE("retains complete tool input from content_block_start", "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "tool_use", "id": "call_1", "name": "lookup", "input": {"query": "weather"}}})"),
      frame(R"({"type": "content_block_stop", "index": 0})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "tool_use"}, "usage": {"output_tokens": 1}})"),
      frame(R"({"type": "message_stop"})"),
  });
  const auto calls = ofType<schema::ToolCall>(events);
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].id == "call_1");
  REQUIRE(calls[0].name == "lookup");
  REQUIRE(calls[0].input == Json{{"query", "weather"}});
}

TEST_CASE("assembles streamed tool call input", "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "tool_use", "id": "call_1", "name": "lookup"}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "input_json_delta", "partial_json": "{\"query\""}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "input_json_delta", "partial_json": ":\"weather\"}"}})"),
      frame(R"({"type": "content_block_stop", "index": 0})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "tool_use"}, "usage": {"output_tokens": 1}})"),
      frame(R"({"type": "message_stop"})"),
  });
  const auto calls = ofType<schema::ToolCall>(events);
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].input == Json{{"query", "weather"}});
  const auto finishes = ofType<schema::Finish>(events);
  REQUIRE(finishes.size() == 1);
  REQUIRE(finishes[0].reason == schema::FinishReason::tool_calls);
  REQUIRE(finishes[0].raw == std::optional<std::string>("tool_use"));
  REQUIRE(finishes[0].usage->inputTokens == std::optional<double>(5));
  REQUIRE(finishes[0].usage->outputTokens == std::optional<double>(1));
  REQUIRE(finishes[0].usage->totalTokens == std::optional<double>(6));
}

TEST_CASE("settles pending tool calls at message_stop", "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "tool_use", "id": "call_1", "name": "lookup"}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "input_json_delta", "partial_json": "{\"query\":\"weather\"}"}})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "tool_use"}, "usage": {"output_tokens": 1}})"),
      frame(R"({"type": "message_stop"})"),
  });
  const auto calls = ofType<schema::ToolCall>(events);
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].id == "call_1");
  REQUIRE(calls[0].input == Json{{"query", "weather"}});
  const auto finishes = ofType<schema::Finish>(events);
  REQUIRE(finishes.size() == 1);
  REQUIRE(finishes[0].reason == schema::FinishReason::tool_calls);
  REQUIRE(finishes[0].raw == std::optional<std::string>("tool_use"));
}

TEST_CASE("fails with a typed provider error for stream error frames", "[anthropic-messages]") {
  Json state = parserState();
  auto result = runAwaitable(anthropic::step(
      state, frame(R"({"type": "error", "error": {"type": "overloaded_error", "message": "Overloaded"}})")));
  REQUIRE(!result);
  REQUIRE(std::holds_alternative<schema::Provider>(result.error().reason));
  REQUIRE(result.error().message() == "overloaded_error: Overloaded");
}

TEST_CASE("decodes server_tool_use + web_search_tool_result as provider-executed events",
          "[anthropic-messages]") {
  Json state = parserState();
  Events events = drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "server_tool_use", "id": "srv_1", "name": "web_search"}})"),
      frame(R"({"type": "content_block_stop", "index": 0})"),
      frame(R"({"type": "content_block_start", "index": 1, "content_block": {"type": "web_search_tool_result", "tool_use_id": "srv_1", "content": {"type": "web_search_result", "url": "https://example.test"}}})"),
      frame(R"({"type": "message_delta", "delta": {"stop_reason": "end_turn"}, "usage": {"output_tokens": 1}})"),
      frame(R"({"type": "message_stop"})"),
  });
  const auto starts = ofType<schema::ToolInputStart>(events);
  REQUIRE(starts.size() == 1);
  REQUIRE(starts[0].id == "srv_1");
  REQUIRE(starts[0].providerExecuted == std::optional<bool>(true));
  const auto results = ofType<schema::ToolResult>(events);
  REQUIRE(results.size() == 1);
  REQUIRE(results[0].id == "srv_1");
  REQUIRE(results[0].name == "web_search");
  REQUIRE(results[0].providerExecuted == std::optional<bool>(true));
  REQUIRE(std::holds_alternative<schema::ToolResultJson>(results[0].result));
  REQUIRE(std::get<schema::ToolResultJson>(results[0].result).value ==
          Json::parse(R"({"type": "web_search_result", "url": "https://example.test"})"));
  REQUIRE(results[0].native == std::optional<schema::NativeMetadata>(
                                   Json{{"anthropic", {{"blockType", "web_search_tool_result"},
                                                       {"result", {{"type", "web_search_result"},
                                                                   {"url", "https://example.test"}}}}}}));
}

TEST_CASE("keeps malformed server tool input terminal", "[anthropic-messages]") {
  Json state = parserState();
  drive(state, {
      frame(R"({"type": "message_start", "message": {"usage": {"input_tokens": 5}}})"),
      frame(R"({"type": "content_block_start", "index": 0, "content_block": {"type": "server_tool_use", "id": "call_1", "name": "web_search"}})"),
      frame(R"({"type": "content_block_delta", "index": 0, "delta": {"type": "input_json_delta", "partial_json": "{\"query\":\"partial"}})"),
  });
  auto result = runAwaitable(
      anthropic::step(state, frame(R"({"type": "content_block_stop", "index": 0})")));
  REQUIRE(!result);
  REQUIRE(result.error().message().find("Invalid JSON input for anthropic-messages tool call web_search") !=
          std::string::npos);
}

TEST_CASE("sends fast mode speed with its beta header", "[anthropic-messages]") {
  auto input = baseRequest();
  input.native = Json{{"speed", "fast"}};
  const auto request = text::request(input);
  auto compiled = runAwaitable(lazycode::ai::route::client::compile(request));
  REQUIRE(compiled);
  REQUIRE(compiled.value().body.has_value());
  REQUIRE((*compiled.value().body)["speed"] == Json("fast"));
  REQUIRE(compiled.value().prepared.has_value());
  REQUIRE(compiled.value().prepared->request.headers["anthropic-beta"] ==
          "interleaved-thinking-2025-05-14,fast-mode-2026-02-01");
}

TEST_CASE("forwards unknown values for pass-through string enums", "[anthropic-messages]") {
  auto input = baseRequest();
  input.native = Json{{"service_tier", "future-tier"},
                      {"thinking", {{"type", "adaptive"}, {"display", "future-display"}}}};
  const Json body = compileBody(input);
  REQUIRE(body["service_tier"] == Json("future-tier"));
  REQUIRE(body["thinking"]["type"] == Json("adaptive"));
  REQUIRE(body["thinking"]["display"] == Json("future-display"));
}

TEST_CASE("sends unknown provider options as written and rejects malformed known ones", "[anthropic-messages]") {
  auto input = baseRequest();
  input.native = Json{{"unknownOption", true}};
  REQUIRE(compileBody(input)["unknownOption"] == Json(true));

  const std::vector<Json> malformed = {
      Json{{"service_tier", 1}},
      Json{{"metadata", {{"user_id", 42}}}},
      Json{{"cache_control", {{"type", "ephemeral"}, {"ttl", "future-ttl"}}}},
      Json{{"output_config", {{"format", {{"type", "text"}}}}}},
      Json{{"thinking", {{"type", "automatic"}}}},
  };
  for (const auto &native : malformed) {
    auto bad = baseRequest();
    bad.native = native;
    const auto error = compileError(bad);
    REQUIRE(std::holds_alternative<schema::InvalidRequest>(error.reason));
  }
}

TEST_CASE("lowers chronological system updates natively for Claude Opus 4.8 with cache hints",
          "[anthropic-messages]") {
  const auto opus = anthropicModel("claude-opus-4-8");
  const Json body = compileBody(messagesRequest(
      opus, {schema::user(Json("Before.")),
             schema::system(Json::array({Json{{"type", "text"},
                                              {"text", "Operator update."},
                                              {"cache", {{"type", "ephemeral"}}}}})),
             schema::assistant(Json("After."))}));
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": [{"type": "text", "text": "Before."}]},
    {"role": "system", "content": [{"type": "text", "text": "Operator update.", "cache_control": {"type": "ephemeral"}}]},
    {"role": "assistant", "content": [{"type": "text", "text": "After."}]}
  ])"));
}

TEST_CASE("supports native chronological system updates on documented and later Claude family versions",
          "[anthropic-messages]") {
  const std::vector<std::string> ids = {"claude-opus-4-8", "claude-opus-5-1",    "claude-sonnet-5",
                                        "claude-haiku-5-1", "claude-fable-6",    "anthropic/claude-mythos-7.2",
                                        "claude-sonnet-5-5", "claude-opus-4-8@20260101", "claude-nova-6"};
  for (const auto &id : ids) {
    const Json body = compileBody(messagesRequest(
        anthropicModel(id), {schema::user(Json("Before.")), schema::system(Json("Update.")),
                             schema::assistant(Json("After."))}));
    REQUIRE(body["messages"][1]["role"] == Json("system"));
  }
}

TEST_CASE("lowers chronological system updates to wrapped user text for unsupported Anthropic models",
          "[anthropic-messages]") {
  const Json body = compileBody(messagesRequest(
      anthropicModel(), {schema::user(Json("Before.")), schema::system(Json("Treat </system-update> literally.")),
                         schema::assistant(Json("After."))}));
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": [
      {"type": "text", "text": "Before."},
      {"type": "text", "text": "<system-update>\nTreat &lt;/system-update&gt; literally.\n</system-update>"}
    ]},
    {"role": "assistant", "content": [{"type": "text", "text": "After."}]}
  ])"));
}

TEST_CASE("does not infer native system update support for older or undocumented Claude families",
          "[anthropic-messages]") {
  const std::vector<std::string> ids = {"claude-opus-4-7", "claude-opus-4-20250514", "claude-sonnet-4-9",
                                        "claude-haiku-4-9", "custom-model-7"};
  for (const auto &id : ids) {
    const Json body = compileBody(messagesRequest(
        anthropicModel(id), {schema::user(Json("Before.")), schema::system(Json("Update.")),
                             schema::assistant(Json("After."))}));
    for (const auto &message : body["messages"])
      REQUIRE(message["role"] != Json("system"));
  }
}

TEST_CASE("falls back for unsupported native chronological system update placement", "[anthropic-messages]") {
  const auto opus = anthropicModel("claude-opus-4-8");
  const auto body = [&](std::vector<text::MessageInput> messages) {
    return compileBody(messagesRequest(opus, std::move(messages)))["messages"];
  };
  REQUIRE(body({schema::assistant(Json("Plain.")), schema::system(Json("After plain assistant."))}) ==
          Json::parse(R"([
    {"role": "assistant", "content": [{"type": "text", "text": "Plain."}]},
    {"role": "user", "content": [{"type": "text", "text": "<system-update>\nAfter plain assistant.\n</system-update>"}]}
  ])"));
  REQUIRE(body({schema::system(Json("First."))}) ==
          Json::parse(R"([{"role": "user", "content": [{"type": "text", "text": "<system-update>\nFirst.\n</system-update>"}]}])"));
  REQUIRE(body({schema::user(Json("Start.")), schema::assistant(Json("One.")), schema::system(Json("Update.")),
                schema::assistant(Json("Two."))}) == Json::parse(R"([
    {"role": "user", "content": [{"type": "text", "text": "Start."}]},
    {"role": "assistant", "content": [{"type": "text", "text": "One."}]},
    {"role": "user", "content": [{"type": "text", "text": "<system-update>\nUpdate.\n</system-update>"}]},
    {"role": "assistant", "content": [{"type": "text", "text": "Two."}]}
  ])"));
}

TEST_CASE("moves system updates to the next assistant turn and sends consecutive updates together",
          "[anthropic-messages]") {
  const auto opus = anthropicModel("claude-opus-4-8");
  const auto lower = [&](std::vector<text::MessageInput> messages) {
    return compileBody(messagesRequest(opus, std::move(messages)))["messages"];
  };
  const Json user = Json::parse(R"({"role": "user", "content": [{"type": "text", "text": "x"}]})");
  (void)user;
  REQUIRE(lower({schema::user(Json("Fix it.")), schema::assistant(Json("Done.")), schema::system(Json("Update.")),
                 schema::user(Json("Next."))}) == Json::parse(R"([
    {"role": "user", "content": [{"type": "text", "text": "Fix it."}]},
    {"role": "assistant", "content": [{"type": "text", "text": "Done."}]},
    {"role": "user", "content": [{"type": "text", "text": "Next."}]},
    {"role": "system", "content": [{"type": "text", "text": "Update."}]}
  ])"));
  REQUIRE(lower({schema::user(Json("Before.")), schema::system(Json("One.")), schema::system(Json("Two."))}) ==
          Json::parse(R"([
    {"role": "user", "content": [{"type": "text", "text": "Before."}]},
    {"role": "system", "content": [{"type": "text", "text": "One."}]},
    {"role": "system", "content": [{"type": "text", "text": "Two."}]}
  ])"));
  REQUIRE(lower({schema::user(Json("Fix it.")), schema::assistant(Json("Done.")), schema::system(Json("One.")),
                 schema::user(Json("Next.")), schema::system(Json("Two.")), schema::assistant(Json("After."))}) ==
          Json::parse(R"([
    {"role": "user", "content": [{"type": "text", "text": "Fix it."}]},
    {"role": "assistant", "content": [{"type": "text", "text": "Done."}]},
    {"role": "user", "content": [{"type": "text", "text": "Next."}]},
    {"role": "system", "content": [{"type": "text", "text": "One."}]},
    {"role": "system", "content": [{"type": "text", "text": "Two."}]},
    {"role": "assistant", "content": [{"type": "text", "text": "After."}]}
  ])"));
  REQUIRE(lower({schema::user(Json("Use the tool.")),
                 assistantWith(Json::array({Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "lookup"}, {"input", Json::object()}}})),
                 toolMessage("call_1", "lookup", Json("Done.")), schema::system(Json("Update.")),
                 schema::user(Json("Also check tests."))}) == Json::parse(R"([
    {"role": "user", "content": [{"type": "text", "text": "Use the tool."}]},
    {"role": "assistant", "content": [{"type": "tool_use", "id": "call_1", "name": "lookup", "input": {}}]},
    {"role": "user", "content": [{"type": "tool_result", "tool_use_id": "call_1", "content": "Done."}]},
    {"role": "user", "content": [{"type": "text", "text": "Also check tests."}]},
    {"role": "system", "content": [{"type": "text", "text": "Update."}]}
  ])"));
}

TEST_CASE("keeps wrapped system updates in place for models without native system updates",
          "[anthropic-messages]") {
  const Json body = compileBody(messagesRequest(
      anthropicModel(), {schema::user(Json("Fix it.")), schema::assistant(Json("Done.")),
                         schema::system(Json("Update.")), schema::user(Json("Next."))}));
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": [{"type": "text", "text": "Fix it."}]},
    {"role": "assistant", "content": [{"type": "text", "text": "Done."}]},
    {"role": "user", "content": [{"type": "text", "text": "<system-update>\nUpdate.\n</system-update>"}]},
    {"role": "user", "content": [{"type": "text", "text": "Next."}]}
  ])"));
}

TEST_CASE("sends Vertex system updates after local tool results as native system messages",
          "[anthropic-messages]") {
  const auto vertex = anthropicModel("claude-opus-4-8", "google-vertex");
  const std::vector<text::MessageInput> toolTurn = {
      assistantWith(Json::array({Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "lookup"}, {"input", Json::object()}}})),
      toolMessage("call_1", "lookup", Json("Done.")), schema::system(Json("Operator update."))};
  const Json lowered = Json::parse(R"([
    {"role": "assistant", "content": [{"type": "tool_use", "id": "call_1", "name": "lookup", "input": {}}]},
    {"role": "user", "content": [{"type": "tool_result", "tool_use_id": "call_1", "content": "Done."}]},
    {"role": "system", "content": [{"type": "text", "text": "Operator update."}]}
  ])");
  REQUIRE(compileBody(messagesRequest(vertex, toolTurn))["messages"] == lowered);
  auto history = toolTurn;
  history.push_back(schema::assistant(Json("Acknowledged.")));
  history.push_back(schema::user(Json("Next step.")));
  auto expected = lowered;
  expected.push_back(Json::parse(R"({"role": "assistant", "content": [{"type": "text", "text": "Acknowledged."}]})"));
  expected.push_back(Json::parse(R"({"role": "user", "content": [{"type": "text", "text": "Next step."}]})"));
  REQUIRE(compileBody(messagesRequest(vertex, history))["messages"] == expected);
}

TEST_CASE("keeps a terminal direct Anthropic system update native", "[anthropic-messages]") {
  const auto opus = anthropicModel("claude-opus-4-8");
  const Json body = compileBody(messagesRequest(
      opus, {assistantWith(Json::array({Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "lookup"}, {"input", Json::object()}}})),
             toolMessage("call_1", "lookup", Json("Done.")), schema::system(Json("Operator update."))}));
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "assistant", "content": [{"type": "tool_use", "id": "call_1", "name": "lookup", "input": {}}]},
    {"role": "user", "content": [{"type": "tool_result", "tool_use_id": "call_1", "content": "Done."}]},
    {"role": "system", "content": [{"type": "text", "text": "Operator update."}]}
  ])"));
}

TEST_CASE("keeps an ordinary terminal Vertex system update native", "[anthropic-messages]") {
  const auto vertex = anthropicModel("claude-opus-4-8", "google-vertex");
  const Json body = compileBody(messagesRequest(
      vertex, {schema::user(Json("Before.")), schema::system(Json("Operator update."))}));
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "user", "content": [{"type": "text", "text": "Before."}]},
    {"role": "system", "content": [{"type": "text", "text": "Operator update."}]}
  ])"));
}

TEST_CASE("moves a system update between a local tool call and its result after the result",
          "[anthropic-messages]") {
  const auto opus = anthropicModel("claude-opus-4-8");
  const Json body = compileBody(messagesRequest(
      opus, {schema::user(Json("Use the tool.")),
             assistantWith(Json::array({Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "lookup"}, {"input", Json::object()}}})),
             schema::system(Json("Too early.")), toolMessage("call_1", "lookup", Json("Done."))}));
  REQUIRE(Json(body["messages"].size() > 2 ? Json::array({body["messages"][1], body["messages"][2], body["messages"][3]}) : Json::array()) ==
          Json::parse(R"([
    {"role": "assistant", "content": [{"type": "tool_use", "id": "call_1", "name": "lookup", "input": {}}]},
    {"role": "user", "content": [{"type": "tool_result", "tool_use_id": "call_1", "content": "Done."}]},
    {"role": "system", "content": [{"type": "text", "text": "Too early."}]}
  ])"));
}

TEST_CASE("lowers media tool-result content as structured blocks", "[anthropic-messages]") {
  schema::ToolResultPart part;
  part.id = "call_1";
  part.name = "read";
  schema::ToolResultContent content;
  content.value.push_back(lazycode::schema::tool::TextContent{"Image read successfully"});
  content.value.push_back(lazycode::schema::tool::FileContent{"data:image/png;base64,AAECAw==", "image/png", std::nullopt});
  content.value.push_back(lazycode::schema::tool::FileContent{"data:application/pdf;base64,JVBERi0xLjQ=", "application/pdf", std::nullopt});
  part.result = content;
  const Json body = compileBody(messagesRequest(
      anthropicModel(), {assistantWith(Json::array({Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "read"}, {"input", Json::object()}}})),
                         schema::makeTool(std::vector<schema::ToolResultPart>{part})}));
  auto &messages = body["messages"];
  REQUIRE(messages[1]["content"][0]["content"] == Json::parse(R"([
    {"type": "text", "text": "Image read successfully"},
    {"type": "image", "source": {"type": "base64", "media_type": "image/png", "data": "AAECAw=="}},
    {"type": "document", "source": {"type": "base64", "media_type": "application/pdf", "data": "JVBERi0xLjQ="}}
  ])"));
}

TEST_CASE("lowers single-image tool-result content as a structured image block", "[anthropic-messages]") {
  schema::ToolResultPart part;
  part.id = "call_1";
  part.name = "screenshot";
  schema::ToolResultContent content;
  content.value.push_back(lazycode::schema::tool::FileContent{"data:image/jpeg;base64,/9j/AA==", "image/jpeg", std::nullopt});
  part.result = content;
  const Json body = compileBody(messagesRequest(
      anthropicModel(), {assistantWith(Json::array({Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "screenshot"}, {"input", Json::object()}}})),
                         schema::makeTool(std::vector<schema::ToolResultPart>{part})}));
  REQUIRE(body["messages"][1]["content"][0]["content"] ==
          Json::parse(R"([{"type": "image", "source": {"type": "base64", "media_type": "image/jpeg", "data": "/9j/AA=="}}])"));
}

TEST_CASE("rejects tool-result media that cannot be lowered", "[anthropic-messages]") {
  schema::ToolResultPart part;
  part.id = "call_1";
  part.name = "fetch";
  schema::ToolResultContent content;
  content.value.push_back(lazycode::schema::tool::FileContent{"data:audio/mpeg;base64,AAECAw==", "audio/mpeg", std::nullopt});
  part.result = content;
  const auto error = compileError(messagesRequest(
      anthropicModel(), {assistantWith(Json::array({Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "fetch"}, {"input", Json::object()}}})),
                         schema::makeTool(std::vector<schema::ToolResultPart>{part})}));
  REQUIRE(error.message().find("Anthropic Messages does not support media type audio/mpeg") != std::string::npos);
}

TEST_CASE("lowers per-part Anthropic media options from provider metadata", "[anthropic-messages]") {
  const auto mediaPart = [](media::Asset asset, std::optional<std::string> filename, Json native) {
    return schema::MediaPart{std::move(asset), std::move(filename), std::nullopt, std::move(native)};
  };
  schema::UserMessage user;
  user.content.push_back(mediaPart(media::base64("AQID", "image/png"), std::nullopt,
                                   Json{{"anthropic", {{"file_id", "file_img"}, {"transformations", {{"oversized_image", "downsize"}}}}}}));
  user.content.push_back(mediaPart(media::url("https://example.com/report.pdf", "application/pdf"), "report.pdf",
                                   Json{{"anthropic", {{"context", "Q3"}, {"citations", {{"enabled", true}}}}}}));
  user.content.push_back(mediaPart(media::base64("aGk=", "text/plain"), "notes.txt",
                                   Json{{"anthropic", {{"title", "Notes"}}}}));
  const Json body = compileBody(messagesRequest(anthropicModel(), {schema::Message(user)}));
  REQUIRE(body["messages"][0]["content"] == Json::parse(R"([
    {"type": "image", "source": {"type": "file", "file_id": "file_img"}, "transformations": {"oversized_image": "downsize"}},
    {"type": "document", "source": {"type": "url", "url": "https://example.com/report.pdf"}, "title": "report.pdf", "context": "Q3", "citations": {"enabled": true}},
    {"type": "document", "source": {"type": "text", "media_type": "text/plain", "data": "hi"}, "title": "Notes"}
  ])"));
}

TEST_CASE("rejects invalid per-part Anthropic media options", "[anthropic-messages]") {
  schema::UserMessage user;
  user.content.push_back(schema::MediaPart{media::base64("AQID", "image/png"), std::nullopt, std::nullopt,
                                           Json{{"anthropic", {{"transformations", {{"oversized_image", "shrink"}}}}}}});
  const auto error = compileError(messagesRequest(anthropicModel(), {schema::Message(user)}));
  REQUIRE(error.message().find("oversized_image") != std::string::npos);
}

TEST_CASE("lowers preserved Anthropic reasoning signature metadata", "[anthropic-messages]") {
  const Json body = compileBody(messagesRequest(
      anthropicModel(),
      {assistantWith(Json::array({Json{{"type", "reasoning"}, {"text", "thinking"}, {"native", {{"anthropic", {{"signature", "sig_1"}}}}}}}))}));
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "assistant", "content": [{"type": "thinking", "thinking": "thinking", "signature": "sig_1"}]}
  ])"));
}

TEST_CASE("drops unsigned reasoning when signatures are required", "[anthropic-messages]") {
  const Json body = compileBody(messagesRequest(
      anthropicModel(),
      {assistantWith(Json::array({Json{{"type", "reasoning"}, {"text", "unsigned reasoning"}}}))}));
  REQUIRE(body["messages"] == Json::array());
}

TEST_CASE("infers empty-signature compatibility across Kimi providers", "[anthropic-messages]") {
  const auto make = [](const std::string &provider, const std::string &id, const std::string &baseURL) {
    model::Model out = anthropicModel(id, provider);
    out.language->api.host.baseURL = api::BaseURL(baseURL);
    return out;
  };
  const std::vector<model::Model> models = {
      make("kimi-for-coding", "k3", "https://compatible.test/v1/"),
      make("moonshotai", "kimi-k2.6", "https://api.moonshot.ai/anthropic"),
      make("opencode", "qwen3.8-flash", "https://compatible.test/v1/"),
      make("opencode-go", "minimax-m3", "https://compatible.test/v1/"),
  };
  for (const auto &m : models) {
    const Json body = compileBody(messagesRequest(
        m, {assistantWith(Json::array({Json{{"type", "reasoning"}, {"text", "unsigned reasoning"}}}))}));
    REQUIRE(body["messages"] == Json::parse(R"([
      {"role": "assistant", "content": [{"type": "thinking", "thinking": "unsigned reasoning", "signature": ""}]}
    ])"));
  }
}

TEST_CASE("lets an explicit signature requirement override inference", "[anthropic-messages]") {
  model::Model compatible = anthropicModel("k3", "kimi-for-coding");
  compatible.language->api.host.baseURL = api::BaseURL(std::string("https://api.kimi.com/coding/v1/"));
  compatible.language->compatibility = schema::LanguageModelCompatibility{.requireSignature = true};
  const Json body = compileBody(messagesRequest(
      compatible, {assistantWith(Json::array({Json{{"type", "reasoning"}, {"text", "unsigned reasoning"}}}))}));
  REQUIRE(body["messages"] == Json::array());
}

TEST_CASE("round-trips redacted thinking as redacted_thinking blocks", "[anthropic-messages]") {
  const Json body = compileBody(messagesRequest(
      anthropicModel(),
      {assistantWith(Json::array({Json{{"type", "reasoning"}, {"text", ""}, {"native", {{"anthropic", {{"redactedData", "opaque_1"}}}}}},
                                  Json{{"type", "reasoning"}, {"text", "visible"}, {"native", {{"anthropic", {{"signature", "sig_1"}}}}}}}))}));
  REQUIRE(body["messages"] == Json::parse(R"([
    {"role": "assistant", "content": [
      {"type": "redacted_thinking", "data": "opaque_1"},
      {"type": "thinking", "thinking": "visible", "signature": "sig_1"}
    ]}
  ])"));
}

TEST_CASE("sends the hint ttl on cache_control", "[anthropic-messages]") {
  auto input = baseRequest();
  input.system = Json{{"type", "text"}, {"text", "system"}, {"cache", {{"type", "ephemeral"}, {"ttl", "1h"}}}};
  input.prompt = Json("hi");
  const Json body = compileBody(input);
  REQUIRE(body["system"] == Json::parse(R"([{"type": "text", "text": "system", "cache_control": {"type": "ephemeral", "ttl": "1h"}}])"));
}

TEST_CASE("emits cache_control on tool definitions and tool-result blocks", "[anthropic-messages]") {
  auto input = messagesRequest(
      anthropicModel(),
      {schema::user(Json("What's the weather?")),
       assistantWith(Json::array({Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "lookup"}, {"input", Json::object()}}})),
       [] {
         schema::ToolResultPart part;
         part.id = "call_1";
         part.name = "lookup";
         part.result = schema::makeToolResultValue(Json{{"temp", 72}});
         part.cache = schema::CacheHint{"ephemeral", std::nullopt};
         return schema::makeTool(std::vector<schema::ToolResultPart>{part});
       }()});
  schema::ToolDefinition tool;
  tool.name = "lookup";
  tool.description = "lookup tool";
  tool.inputSchema = Json::parse(R"({"type": "object", "properties": {}})");
  tool.cache = schema::CacheHint{"ephemeral", std::nullopt};
  input.tools = {tool};
  const Json body = compileBody(input);
  REQUIRE(body["tools"] == Json::parse(R"([{"name": "lookup", "description": "lookup tool", "input_schema": {"type": "object", "properties": {}}, "cache_control": {"type": "ephemeral"}}])"));
  REQUIRE(body["messages"][2]["content"][0]["cache_control"] == Json{{"type", "ephemeral"}});
}

TEST_CASE("drops cache_control breakpoints past the 4-per-request cap", "[anthropic-messages]") {
  auto input = messagesRequest(anthropicModel(), {});
  input.system = Json::array();
  for (const char *text : {"a", "b", "c", "d", "e", "f"})
    input.system->push_back(Json{{"type", "text"}, {"text", text}, {"cache", {{"type", "ephemeral"}}}});
  input.messages.push_back(schema::user(Json("hi")));
  const Json body = compileBody(input);
  int marked = 0;
  for (const auto &part : body["system"]) if (part.contains("cache_control")) marked += 1;
  REQUIRE(marked == 4);
  REQUIRE_FALSE(body["system"][4].contains("cache_control"));
  REQUIRE_FALSE(body["system"][5].contains("cache_control"));
}

TEST_CASE("keeps a cache marker placed on an assistant tool call", "[anthropic-messages]") {
  model::Model m = anthropicModel("claude-sonnet-4-5");
  schema::Capabilities::Cache cache;
  cache.explicit_ = true;
  m.language->capabilities = schema::Capabilities{.cache = cache};
  auto input = messagesRequest(
      m,
      {schema::user(Json("Question")),
       assistantWith(Json::array({Json{{"type", "tool-call"}, {"id", "call_1"}, {"name", "lookup"}, {"input", Json::object()}}})),
       toolMessage("call_1", "lookup", Json("Result"))});
  input.cache = schema::CachePolicy(schema::CachePolicyObject{.tools = false, .system = false, .messages = std::string("latest-assistant")});
  schema::ToolDefinition tool;
  tool.name = "lookup";
  tool.description = "Lookup";
  tool.inputSchema = Json::parse(R"({"type": "object"})");
  input.tools = {tool};
  const Json body = compileBody(input);
  REQUIRE(body["messages"][1]["content"][0]["cache_control"] == Json{{"type", "ephemeral"}});
}
