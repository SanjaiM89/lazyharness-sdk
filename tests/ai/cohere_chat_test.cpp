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
#include "ai/route/executor.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/route/request.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "ai/text_runtime.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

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
  out.language->api.host.baseURL = api::BaseURL(std::string(cohere::DEFAULT_BASE_URL));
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

namespace {

using Events = std::vector<schema::StreamEvent>;

Events runStep(Json &state, const Json &event) {
  auto result = runAwaitable(cohere::step(state, event));
  REQUIRE(result);
  state = result.value().first;
  return result.value().second;
}

Json decoded(const std::string &frame) {
  auto event = cohere::decodeEvent(frame);
  REQUIRE(event);
  return event.value();
}

}  // namespace

TEST_CASE("Cohere maps inclusive usage while retaining distinct billed units", "[cohere-chat]") {
  Json state = cohere::initialState();
  for (const auto &frame : {
           R"({"type": "message-start"})",
           R"({"type": "content-start", "index": 0, "delta": {"message": {"content": {"type": "thinking", "thinking": ""}}}})",
           R"({"type": "content-delta", "index": 0, "delta": {"message": {"content": {"thinking": "Think"}}}})",
           R"({"type": "content-end", "index": 0})",
           R"({"type": "content-start", "index": 1, "delta": {"message": {"content": {"type": "text", "text": ""}}}})",
           R"({"type": "content-delta", "index": 1, "delta": {"message": {"content": {"text": "OK"}}}})",
           R"({"type": "content-end", "index": 1})",
           R"({"type": "message-end", "delta": {"finish_reason": "COMPLETE", "usage": {
              "tokens": {"input_tokens": 100, "output_tokens": 20, "reasoning_tokens": 10},
              "billed_units": {"input_tokens": 30, "output_tokens": 15},
              "cached_tokens": 60}}})",
       }) {
    runStep(state, decoded(frame));
  }
  REQUIRE(state["finished"] == Json(true));

  // Re-run the stream collecting the events.
  Json replay = cohere::initialState();
  Events all;
  for (const auto &frame : {
           R"({"type": "message-start"})",
           R"({"type": "content-delta", "index": 0, "delta": {"message": {"content": {"thinking": "Think"}}}})",
           R"({"type": "content-end", "index": 0})",
           R"({"type": "content-delta", "index": 1, "delta": {"message": {"content": {"text": "OK"}}}})",
           R"({"type": "content-end", "index": 1})",
           R"({"type": "message-end", "delta": {"finish_reason": "COMPLETE", "usage": {
              "tokens": {"input_tokens": 100, "output_tokens": 20, "reasoning_tokens": 10},
              "billed_units": {"input_tokens": 30, "output_tokens": 15},
              "cached_tokens": 60}}})",
       }) {
    for (auto &event : runStep(replay, decoded(frame))) all.push_back(std::move(event));
  }
  std::optional<schema::Usage> usage;
  for (const auto &event : all)
    if (const auto *finish = std::get_if<schema::Finish>(&event)) usage = finish->usage;
  REQUIRE(usage.has_value());
  REQUIRE(usage->inputTokens == std::optional<double>(100));
  REQUIRE(usage->nonCachedInputTokens == std::optional<double>(40));
  REQUIRE(usage->cacheReadInputTokens == std::optional<double>(60));
  REQUIRE(usage->outputTokens == std::optional<double>(20));
  REQUIRE(usage->reasoningTokens == std::optional<double>(10));
  REQUIRE(usage->totalTokens == std::optional<double>(120));
  REQUIRE(usage->native == std::optional<schema::NativeMetadata>(Json::parse(R"({"cohere": {
    "tokens": {"input_tokens": 100, "output_tokens": 20, "reasoning_tokens": 10},
    "billed_units": {"input_tokens": 30, "output_tokens": 15},
    "cached_tokens": 60}})")));
}

TEST_CASE("Cohere ignores unknown stream events but rejects malformed known ones", "[cohere-chat]") {
  REQUIRE(decoded(R"({"type": "debug", "detail": "new event type"})") == Json::parse(R"({"type": "unknown"})"));
  Json state = cohere::initialState();
  REQUIRE(runStep(state, decoded(R"({"type": "debug"})")).empty());

  const auto error = cohere::decodeEvent(R"({"type": "content-delta", "delta": {"message": {"content": {"text": "OK"}}}})");
  REQUIRE(!error);
  REQUIRE(std::holds_alternative<schema::InvalidOutput>(error.error().reason));
}

TEST_CASE("Cohere fails a stream that ends with finish_reason ERROR or TIMEOUT", "[cohere-chat]") {
  for (const auto &[finish, problem] :
       {std::pair<std::string, schema::ProviderProblem>{"ERROR", schema::ProviderProblem::unknown},
        {"TIMEOUT", schema::ProviderProblem::internal}}) {
    Json state = cohere::initialState();
    runStep(state, decoded(R"({"type": "message-start"})"));
    runStep(state, decoded(R"({"type": "content-delta", "index": 0, "delta": {"message": {"content": {"text": "Partial ans"}}}})"));
    const Json event = decoded(R"({"type": "message-end", "delta": {"finish_reason": ")" + finish + R"("}})");
    const auto result = runAwaitable(cohere::step(state, event));
    REQUIRE(!result);
    REQUIRE(std::holds_alternative<schema::Provider>(result.error().reason));
    REQUIRE(std::get<schema::Provider>(result.error().reason).problem == problem);
  }
}

TEST_CASE("Cohere preserves native tool plans in continued history", "[cohere-chat]") {
  Json state = cohere::initialState();
  Events events;
  const auto push = [&](const char *frame) {
    for (auto &event : runStep(state, decoded(frame))) events.push_back(std::move(event));
  };
  push(R"({"type": "message-start"})");
  push(R"({"type": "tool-plan-delta", "delta": {"message": {"tool_plan": "Look up the weather."}}})");
  push(R"({"type": "tool-call-start", "index": 0, "delta": {"message": {"tool_calls": {"id": "lookup-1", "function": {"name": "lookup", "arguments": ""}}}}})");
  push(R"({"type": "tool-call-delta", "index": 0, "delta": {"message": {"tool_calls": {"function": {"arguments": "{\"city\":\"Paris\"}"}}}}})");
  push(R"({"type": "tool-call-end", "index": 0})");
  push(R"({"type": "message-end", "delta": {"finish_reason": "TOOL_CALL"}})");

  bool planned = false;
  for (const auto &event : events)
    if (const auto *delta = std::get_if<schema::ReasoningDelta>(&event))
      planned = planned || delta->native == std::optional<schema::NativeMetadata>(Json{{"cohere", {{"toolPlan", true}}}});
  REQUIRE(planned);

  std::optional<schema::ToolCall> call;
  for (const auto &event : events)
    if (const auto *found = std::get_if<schema::ToolCall>(&event)) call = *found;
  REQUIRE(call.has_value());
  REQUIRE(call->id == "lookup-1");
  REQUIRE(call->input == Json{{"city", "Paris"}});

  const std::string body =
      "data: {\"type\":\"message-start\"}\n\n"
      "data: {\"type\":\"tool-plan-delta\",\"delta\":{\"message\":{\"tool_plan\":\"Look up the weather.\"}}}\n\n"
      "data: {\"type\":\"tool-call-start\",\"index\":0,\"delta\":{\"message\":{\"tool_calls\":{\"id\":\"lookup-1\",\"function\":{\"name\":\"lookup\",\"arguments\":\"\"}}}}}\n\n"
      "data: {\"type\":\"tool-call-delta\",\"index\":0,\"delta\":{\"message\":{\"tool_calls\":{\"function\":{\"arguments\":\"{\\\"city\\\":\\\"Paris\\\"}\"}}}}}\n\n"
      "data: {\"type\":\"tool-call-end\",\"index\":0}\n\n"
      "data: {\"type\":\"message-end\",\"delta\":{\"finish_reason\":\"TOOL_CALL\"}}\n\n"
      "data: [DONE]\n\n";
  namespace executor = lazycode::ai::route::executor;
  namespace runtime = lazycode::ai::text_runtime;
  executor::Execute execute =
      [body](const executor::HttpRequest &request, const executor::HttpMiddleware &,
             const executor::ExecuteOptions &)
      -> asio::awaitable<lazycode::Result<executor::HttpResponse, schema::AIError>> {
    executor::HttpResponse response;
    response.request = request;
    response.status = 200;
    response.headers["content-type"] = "text/event-stream";
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>({body});
    co_return lazycode::Result<executor::HttpResponse, schema::AIError>::ok(std::move(response));
  };
  const auto service = client::textOperations(executor::Interface{execute});
  auto generated = runAwaitable(runtime::generate(service, text::request(input("command-a-03-2025"))));
  REQUIRE(generated);
  const auto calls = schema::toolCalls(generated.value().message);
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].input == Json{{"city", "Paris"}});

  schema::ToolResultPart toolResult{.id = "lookup-1", .name = "lookup",
                                    .result = schema::defaultToolResultValue(Json{{"sunny", true}})};
  auto continued = input("command-a-03-2025");
  continued.prompt.reset();
  continued.messages = {schema::Message(generated.value().message), schema::makeTool({toolResult})};
  const Json continuedBody = compileBody(text::request(continued));
  REQUIRE(continuedBody["messages"][0]["role"] == Json("assistant"));
  REQUIRE(continuedBody["messages"][0]["tool_plan"] == Json("Look up the weather."));
  REQUIRE(continuedBody["messages"][0]["tool_calls"][0]["id"] == Json("lookup-1"));
  REQUIRE(continuedBody["messages"][1]["role"] == Json("tool"));
  REQUIRE(continuedBody["messages"][1]["tool_call_id"] == Json("lookup-1"));
}

TEST_CASE("Cohere signals completion only at message-end", "[cohere-chat]") {
  REQUIRE(!cohere::terminal(decoded(R"({"type": "message-start"})")));
  REQUIRE(cohere::terminal(decoded(R"({"type": "message-end", "delta": {"finish_reason": "COMPLETE"}})")));
}
