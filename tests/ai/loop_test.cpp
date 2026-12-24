#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/testing.hpp"
#include "ai/text.hpp"
#include "ai/text_runtime.hpp"
#include "ai/tool.hpp"
#include "ai/tool_updates.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace model = lazycode::ai::model;
namespace schema = lazycode::ai::schema;
namespace testing = lazycode::ai::testing;
namespace text = lazycode::ai::text;
namespace runtime = lazycode::ai::text_runtime;
namespace tool = lazycode::ai::tool;

using Json = lazycode::schema::Json;
using Outcome = lazycode::Result<Json, schema::ToolFailure>;
using Events = std::vector<schema::StreamEvent>;

model::Model languageModel() {
  api::LanguageApi value;
  value.name = "chat-completions";
  model::Model out;
  out.kind = api::Kind::language;
  out.id = "fictional-model";
  out.provider = "fixture";
  out.language = model::LanguageFields{.api = value};
  return out;
}

tool::Config typedConfig(std::string name, std::string description, Json input, std::optional<Json> output) {
  tool::Config config;
  config.name = std::move(name);
  config.description = std::move(description);
  config.input = std::move(input);
  config.output = std::move(output);
  config.typed = true;
  return config;
}

Json readFileInputSchema() {
  return Json{{"type", "object"},
              {"properties", Json{{"path", Json{{"type", "string"}}}}},
              {"required", Json::array({"path"})},
              {"additionalProperties", false}};
}

tool::Tool readFileTool() {
  auto config = typedConfig("read_file", "Read a file.", readFileInputSchema(), Json{{"type", "string"}});
  config.execute = [](const Json &input, const tool::ExecuteContext &) -> asio::awaitable<Outcome> {
    const auto path = input.at("path").get<std::string>();
    if (path == "missing.txt") {
      schema::ToolFailure failure;
      failure.message = "No such file: " + path;
      co_return Outcome::err(std::move(failure));
    }
    co_return Outcome::ok(Json("hello"));
  };
  return tool::build(config);
}

runtime::LoopInput baseInput() {
  runtime::LoopInput input;
  input.model = languageModel();
  input.prompt = Json("Read the file.");
  return input;
}

Events mustEvents(runtime::EventStream stream) {
  auto result = runAwaitable(lazycode::util::runCollect(std::move(stream)));
  REQUIRE(result.hasValue());
  return result.value();
}

template <class... Es>
Events makeEvents(Es &&... events) {
  return Events{std::forward<Es>(events)...};
}

schema::StreamEvent textDeltaEvent(const std::string &id, const std::string &value) {
  schema::TextDelta event;
  event.id = id;
  event.text = value;
  return schema::stream_event::textDelta(std::move(event));
}

schema::StreamEvent toolCallEvent(const std::string &id, const std::string &name, Json input) {
  schema::ToolCall call;
  call.id = id;
  call.name = name;
  call.input = std::move(input);
  return schema::stream_event::toolCall(std::move(call));
}

schema::StreamEvent toolInputErrorEvent(const std::string &id, const std::string &name, const std::string &raw) {
  schema::ToolInputError event;
  event.id = id;
  event.name = name;
  event.raw = raw;
  return schema::stream_event::toolInputError(std::move(event));
}

schema::StreamEvent textStartEvent(const std::string &id) {
  schema::TextStart event;
  event.id = id;
  return schema::stream_event::textStart(std::move(event));
}

schema::StreamEvent textEndEvent(const std::string &id) {
  schema::TextEnd event;
  event.id = id;
  return schema::stream_event::textEnd(std::move(event));
}

}  // namespace

TEST_CASE("runs tool calls and sends the full assistant turn back to the model", "[loop]") {
  testing::TestLLM client;
  const auto readFile = readFileTool();
  client.push(
      testing::toolCalls(
          {textStartEvent("text-1"), textDeltaEvent("text-1", "Reading."), textEndEvent("text-1"),
           toolCallEvent("call-1", "read_file", Json{{"path", "a.txt"}})}),
      testing::text("The file says hello.", "text-2"));
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFile};
  const auto events = mustEvents(runtime::loop(client.operations(), input));
  const auto requests = client.requests();

  REQUIRE(requests.size() == 2);
  REQUIRE(lazycode::ai::nameOf(requests[0].tools.at(0)) == "read_file");
  REQUIRE(requests[1].messages.size() == 3);
  REQUIRE(schema::role(requests[1].messages[0]) == "user");
  REQUIRE(schema::role(requests[1].messages[1]) == "assistant");
  REQUIRE(schema::role(requests[1].messages[2]) == "tool");
  const auto &assistant = std::get<schema::AssistantMessage>(requests[1].messages[1]);
  REQUIRE(assistant.content.size() == 2);
  REQUIRE(std::get<schema::TextPart>(assistant.content[0]).text == "Reading.");
  const auto &call = std::get<schema::ToolCallPart>(assistant.content[1]);
  REQUIRE(call.id == "call-1");
  REQUIRE(call.name == "read_file");
  REQUIRE(call.input == Json{{"path", "a.txt"}});
  const auto &toolMessage = std::get<schema::ToolMessage>(requests[1].messages[2]);
  REQUIRE(toolMessage.content.size() == 1);
  REQUIRE(toolMessage.content[0].id == "call-1");
  REQUIRE(toolMessage.content[0].result ==
          schema::ToolResultValue(schema::ToolResultText{Json("hello")}));

  std::vector<schema::ToolResult> results;
  std::vector<double> stepStarts;
  std::vector<double> stepFinishes;
  std::vector<schema::Finish> finishes;
  for (const auto &event : events) {
    if (const auto *result = std::get_if<schema::ToolResult>(&event)) results.push_back(*result);
    if (const auto *start = std::get_if<schema::StepStart>(&event)) stepStarts.push_back(start->index);
    if (const auto *finish = std::get_if<schema::StepFinish>(&event)) stepFinishes.push_back(finish->index);
    if (const auto *finish = std::get_if<schema::Finish>(&event)) finishes.push_back(*finish);
  }
  REQUIRE(results.size() == 1);
  REQUIRE(results[0].id == "call-1");
  REQUIRE(results[0].result == schema::ToolResultValue(schema::ToolResultText{Json("hello")}));
  REQUIRE(stepStarts == std::vector<double>{0, 1});
  REQUIRE(stepFinishes == std::vector<double>{0, 1});
  REQUIRE(finishes.size() == 1);
  REQUIRE(schema::tag(events.back()) == "finish");
}

TEST_CASE("ends with one finish carrying the final reason and usage summed across steps", "[loop]") {
  testing::TestLLM client;
  schema::Usage firstUsage;
  firstUsage.inputTokens = 10;
  firstUsage.outputTokens = 4;
  firstUsage.contextTokens = 10;
  firstUsage.cost = schema::Usage::Cost{0.5, schema::Usage::Cost::Source::provider};
  testing::CompleteOptions first;
  first.reason = schema::FinishReason::tool_calls;
  first.usage = firstUsage;
  schema::Usage secondUsage;
  secondUsage.inputTokens = 20;
  secondUsage.outputTokens = 6;
  secondUsage.contextTokens = 20;
  testing::CompleteOptions second;
  second.reason = schema::FinishReason::stop;
  second.usage = secondUsage;
  client.push(testing::complete(first, makeEvents(toolCallEvent("call-1", "read_file", Json{{"path", "a.txt"}}))),
              testing::complete(second, makeEvents(textDeltaEvent("text-1", "Done."))));
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFileTool()};
  const auto events = mustEvents(runtime::loop(client.operations(), input));

  std::vector<std::optional<double>> stepInputs;
  std::vector<schema::Finish> finishes;
  for (const auto &event : events) {
    if (const auto *step = std::get_if<schema::StepFinish>(&event))
      stepInputs.push_back(step->usage ? step->usage->inputTokens : std::nullopt);
    if (const auto *finish = std::get_if<schema::Finish>(&event)) finishes.push_back(*finish);
  }
  REQUIRE(stepInputs == std::vector<std::optional<double>>{10, 20});
  REQUIRE(finishes.size() == 1);
  REQUIRE(&events.back() == &events[events.size() - 1]);
  REQUIRE(schema::tag(events.back()) == "finish");
  REQUIRE(finishes[0].reason == schema::FinishReason::stop);
  REQUIRE(finishes[0].usage.has_value());
  REQUIRE(finishes[0].usage->inputTokens == std::optional<double>(30));
  REQUIRE(finishes[0].usage->outputTokens == std::optional<double>(10));
  REQUIRE(finishes[0].usage->contextTokens == std::optional<double>(20));
  REQUIRE(finishes[0].usage->cost ==
          std::optional<schema::Usage::Cost>(schema::Usage::Cost{0.5, schema::Usage::Cost::Source::provider}));
}

TEST_CASE("sends a failing tool back to the model as an error result", "[loop]") {
  testing::TestLLM client;
  client.push(testing::toolCall("call-1", "read_file", Json{{"path", "missing.txt"}}),
              testing::text("That file does not exist.", "text-1"));
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFileTool()};
  const auto events = mustEvents(runtime::loop(client.operations(), input));
  const auto requests = client.requests();

  std::vector<schema::ToolResult> toolResults;
  int toolEventCount = 0;
  std::vector<std::string> deltas;
  for (const auto &event : events) {
    if (const auto *result = std::get_if<schema::ToolResult>(&event)) toolResults.push_back(*result);
    const auto type = schema::tag(event);
    if (type.rfind("tool-", 0) == 0 && type != "tool-call") ++toolEventCount;
    if (const auto *delta = std::get_if<schema::TextDelta>(&event)) deltas.push_back(delta->text);
  }
  REQUIRE(toolResults.size() == 1);
  REQUIRE(toolResults[0].id == "call-1");
  REQUIRE(toolResults[0].result ==
          schema::ToolResultValue(schema::ToolResultError{Json("No such file: missing.txt")}));
  REQUIRE(toolEventCount == 1);
  const auto &toolMessage = std::get<schema::ToolMessage>(requests[1].messages[2]);
  REQUIRE(toolMessage.content[0].result ==
          schema::ToolResultValue(schema::ToolResultError{Json("No such file: missing.txt")}));
  REQUIRE(deltas == std::vector<std::string>{"That file does not exist."});
}

TEST_CASE("runs Promise tools, projects toModelOutput and fails on a value that breaks the output schema",
          "[loop]") {
  testing::TestLLM client;
  auto config = typedConfig(
      "add", "Add two numbers.",
      Json{{"type", "object"},
           {"properties", Json{{"a", Json{{"type", "number"}}}, {"b", Json{{"type", "number"}}}}},
           {"required", Json::array({"a", "b"})},
           {"additionalProperties", false}},
      Json{{"type", "number"}});
  config.execute = [](const Json &input, const tool::ExecuteContext &) -> asio::awaitable<Outcome> {
    const double a = input.at("a").get<double>();
    const double b = input.at("b").get<double>();
    if (a < 0) co_return Outcome::ok(Json("negative"));
    co_return Outcome::ok(Json(static_cast<long long>(a + b)));
  };
  config.toModelOutput = [](const tool::ModelOutputInput &input) -> std::optional<std::vector<lazycode::schema::tool::Content>> {
    lazycode::schema::tool::TextContent content;
    content.text = "sum=" + input.output.dump();
    return std::vector<lazycode::schema::tool::Content>{content};
  };
  const auto add = tool::build(config);
  client.push(testing::toolCall("call-1", "add", Json{{"a", 2}, {"b", 3}}), testing::text("Done.", "text-1"));
  auto input = baseInput();
  input.prompt = Json("Add.");
  input.tools = std::vector<text::ToolInput>{add};

  const auto events = mustEvents(runtime::loop(client.operations(), input));
  std::vector<schema::ToolResult> results;
  for (const auto &event : events)
    if (const auto *result = std::get_if<schema::ToolResult>(&event)) results.push_back(*result);
  REQUIRE(results.size() == 1);
  REQUIRE(results[0].result == schema::ToolResultValue(schema::ToolResultText{Json("sum=5")}));

  client.push(testing::toolCall("call-2", "add", Json{{"a", -1}, {"b", 0}}), testing::text("Done.", "text-2"));
  auto second = baseInput();
  second.prompt = Json("Add.");
  second.tools = std::vector<text::ToolInput>{add};
  auto outcome = runAwaitable(lazycode::util::runCollect(runtime::loop(client.operations(), second)));
  REQUIRE(!outcome.hasValue());
  REQUIRE(std::holds_alternative<schema::InvalidOutput>(outcome.error().reason));
  REQUIRE(outcome.error().message().find(
              "Tool add returned a value that doesn't match its output schema") != std::string::npos);
  REQUIRE(!outcome.error().isRetryable());
  REQUIRE(client.requests().size() == 3);
}

TEST_CASE("stops when until returns true without running that step's tools", "[loop]") {
  testing::TestLLM client;
  const auto readFile = readFileTool();
  client.always(testing::toolCall("call-1", "read_file", Json{{"path", "a.txt"}}));
  std::vector<size_t> seen;
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFile};
  input.until = [&](const std::vector<schema::TextResponse> &steps) {
    seen.push_back(steps.size());
    const auto calls = schema::toolCalls(steps.back().message);
    REQUIRE(calls.size() == 1);
    REQUIRE(calls[0].id == "call-1");
    return steps.size() >= 2;
  };
  const auto events = mustEvents(runtime::loop(client.operations(), input));
  REQUIRE(seen == std::vector<size_t>{1, 2});
  REQUIRE(client.requests().size() == 2);
  int toolResults = 0;
  for (const auto &event : events)
    if (std::holds_alternative<schema::ToolResult>(event)) ++toolResults;
  REQUIRE(toolResults == 1);
  REQUIRE(schema::tag(events.back()) == "finish");
}

TEST_CASE("sends unparseable tool input back to the model as an error result and continues", "[loop]") {
  testing::TestLLM client;
  const auto readFile = readFileTool();
  client.push(testing::toolCalls(makeEvents(toolInputErrorEvent("call-1", "read_file", "{\"path\": \"a.txt\""))),
              testing::toolCall("call-2", "read_file", Json{{"path", "a.txt"}}),
              testing::text("The file says hello.", "text-1"));
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFile};
  const auto events = mustEvents(runtime::loop(client.operations(), input));
  const auto requests = client.requests();
  const schema::ToolResultValue errorResult = schema::ToolResultError{
      Json(R"(Invalid tool arguments: the input is not valid JSON. Received: {"path": "a.txt")")};

  REQUIRE(requests.size() == 3);
  const auto &assistant = std::get<schema::AssistantMessage>(requests[1].messages[1]);
  REQUIRE(assistant.content.size() == 1);
  const auto &replayed = std::get<schema::ToolCallPart>(assistant.content[0]);
  REQUIRE(replayed.id == "call-1");
  REQUIRE(replayed.name == "read_file");
  REQUIRE(replayed.input == Json::object());
  const auto &toolMessage = std::get<schema::ToolMessage>(requests[1].messages[2]);
  REQUIRE(toolMessage.content[0].id == "call-1");
  REQUIRE(toolMessage.content[0].result == errorResult);
  std::vector<schema::ToolResultValue> results;
  for (const auto &event : events)
    if (const auto *result = std::get_if<schema::ToolResult>(&event)) results.push_back(result->result);
  REQUIRE(results == std::vector<schema::ToolResultValue>{
                        errorResult, schema::ToolResultValue(schema::ToolResultText{Json("hello")})});
}

TEST_CASE("stops at the output token limit without running the step's tool calls", "[loop]") {
  testing::TestLLM client;
  testing::CompleteOptions options;
  options.reason = schema::FinishReason::length;
  client.push(testing::complete(
      options, makeEvents(toolCallEvent("call-1", "read_file", Json{{"path", "a.txt"}}),
                          toolInputErrorEvent("call-2", "read_file", R"({"path": "b")"))));
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFileTool()};
  const auto events = mustEvents(runtime::loop(client.operations(), input));
  REQUIRE(client.requests().size() == 1);
  int toolResults = 0;
  for (const auto &event : events)
    if (std::holds_alternative<schema::ToolResult>(event)) ++toolResults;
  REQUIRE(toolResults == 0);
  REQUIRE(schema::tag(events.back()) == "finish");
  REQUIRE(std::get<schema::Finish>(events.back()).reason == schema::FinishReason::length);
}

TEST_CASE("forces the caller's toolChoice on the first step only", "[loop]") {
  testing::TestLLM client;
  client.push(testing::toolCall("call-1", "read_file", Json{{"path", "a.txt"}}),
              testing::text("The file says hello.", "text-1"));
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFileTool()};
  input.toolChoice = schema::ToolChoice{"required", std::nullopt, true};
  auto collected = runAwaitable(lazycode::util::runCollect(runtime::loop(client.operations(), input)));
  REQUIRE(collected.hasValue());
  const auto requests = client.requests();
  REQUIRE(requests.size() == 2);
  REQUIRE(requests[0].toolChoice ==
          std::optional<schema::ToolChoice>(schema::ToolChoice{"required", std::nullopt, true}));
  REQUIRE(requests[1].toolChoice ==
          std::optional<schema::ToolChoice>(schema::ToolChoice{"auto", std::nullopt, true}));
}

TEST_CASE("ends each step without reading its tool-input deltas' partial input", "[loop]") {
  testing::TestLLM client;
  Events deltas;
  schema::ToolInputStart start;
  start.id = "call-1";
  start.name = "read_file";
  deltas.push_back(schema::stream_event::toolInputStart(start));
  for (int index = 0; index < 100; ++index) {
    schema::ToolInputDelta delta;
    delta.id = "call-1";
    delta.name = "read_file";
    delta.text = "a";
    deltas.push_back(schema::stream_event::toolInputDelta(std::move(delta)));
  }
  deltas.push_back(toolCallEvent("call-1", "read_file", Json{{"path", "a.txt"}}));
  client.push(testing::toolCalls(std::move(deltas)), testing::text("Done.", "text-1"));
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFileTool()};
  const auto events = mustEvents(runtime::loop(client.operations(), input));
  int deltaCount = 0;
  for (const auto &event : events)
    if (std::holds_alternative<schema::ToolInputDelta>(event)) ++deltaCount;
  REQUIRE(deltaCount == 100);
}

TEST_CASE("fails without running tools when a step's stream fails", "[loop]") {
  testing::TestLLM client;
  schema::Provider reason;
  reason.message = "Overloaded";
  reason.problem = schema::ProviderProblem::internal;
  schema::StepStart start;
  start.index = 0;
  schema::AIError error{reason, std::nullopt};
  client.push(testing::failAfter(error, makeEvents(schema::stream_event::stepStart(start),
                                                   toolCallEvent("call-1", "read_file", Json{{"path", "a.txt"}}))));
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFileTool()};
  auto outcome = runAwaitable(lazycode::util::runCollect(runtime::loop(client.operations(), input)));
  REQUIRE(!outcome.hasValue());
  REQUIRE(client.requests().size() == 1);
  REQUIRE(outcome.error().message() == "Overloaded");
  REQUIRE(outcome.error().partial == std::optional<schema::PartialResponse>(schema::PartialResponse{""}));
}

TEST_CASE("sends tools in array order, after wire entries given before them", "[loop]") {
  testing::TestLLM client;
  client.push(testing::text("Done.", "text-1"));
  auto searchConfig = typedConfig("search", "Search.", Json{{"type", "object"}}, std::nullopt);
  const auto search = tool::build(searchConfig);
  auto input = baseInput();
  input.prompt = Json("Hi.");
  Json hosted = Json{{"name", "hosted"}, {"description", "Hosted."}, {"inputSchema", Json::object()}};
  input.tools = std::vector<text::ToolInput>{text::ToolInput(hosted), text::ToolInput(readFileTool()),
                                             text::ToolInput(search)};
  auto generated = runAwaitable(runtime::generate(client.operations(), input));
  REQUIRE(generated.hasValue());
  const auto requests = client.requests();
  REQUIRE(requests.size() == 1);
  REQUIRE(requests[0].tools.size() == 3);
  std::vector<std::string> names;
  for (const auto &entry : requests[0].tools) names.push_back(lazycode::ai::nameOf(entry));
  REQUIRE(names == std::vector<std::string>{"hosted", "read_file", "search"});
}

TEST_CASE("fails the request when two tools share a name", "[loop]") {
  testing::TestLLM client;
  const auto readFile = readFileTool();
  auto copyConfig = typedConfig("read_file", "Read again.", Json{{"type", "string"}}, std::nullopt);
  const auto copy = tool::build(copyConfig);

  auto loopInput = baseInput();
  loopInput.prompt = Json("Hi.");
  loopInput.tools = std::vector<text::ToolInput>{readFile, readFile};
  auto loopOutcome = runAwaitable(lazycode::util::runCollect(runtime::loop(client.operations(), loopInput)));
  REQUIRE(!loopOutcome.hasValue());
  REQUIRE(std::holds_alternative<schema::InvalidRequest>(loopOutcome.error().reason));
  REQUIRE(std::get<schema::InvalidRequest>(loopOutcome.error().reason).message ==
          "Duplicate tool name: read_file");

  auto generateInput = baseInput();
  generateInput.prompt = Json("Hi.");
  generateInput.tools = std::vector<text::ToolInput>{readFile, copy};
  auto generated = runAwaitable(runtime::generate(client.operations(), generateInput));
  REQUIRE(!generated.hasValue());
  REQUIRE(std::get<schema::InvalidRequest>(generated.error().reason).message ==
          "Duplicate tool name: read_file");

  text::RequestInput raw;
  raw.model = languageModel();
  raw.prompt = Json("Hi.");
  raw.tools = std::vector<text::ToolInput>{readFile, copy};
  try {
    (void)text::request(raw);
    FAIL("expected an invalid request");
  } catch (const schema::AIError &error) {
    REQUIRE(std::get<schema::InvalidRequest>(error.reason).message == "Duplicate tool name: read_file");
  }

  text::RequestInput nested;
  nested.model = languageModel();
  nested.prompt = Json("Hi.");
  nested.tools = std::vector<text::ToolInput>{Json::parse(R"({
    "type": "namespace",
    "name": "crm",
    "description": "CRM tools",
    "tools": [
      {"name": "lookup", "description": "first", "inputSchema": {}},
      {"name": "lookup", "description": "second", "inputSchema": {}}
    ]
  })")};
  try {
    (void)text::request(nested);
    FAIL("expected an invalid request");
  } catch (const schema::AIError &error) {
    REQUIRE(std::get<schema::InvalidRequest>(error.reason).message == "Duplicate tool name: crm.lookup");
  }

  text::RequestInput shared;
  shared.model = languageModel();
  shared.prompt = Json("Hi.");
  shared.tools = std::vector<text::ToolInput>{
      Json{{"name", "crm"}, {"description", "Top-level CRM tool"}, {"inputSchema", Json::object()}},
      Json{{"type", "namespace"},
           {"name", "crm"},
           {"description", "CRM tools"},
           {"tools", Json::array({Json{{"name", "lookup"},
                                       {"description", "lookup"},
                                       {"inputSchema", Json::object()}}})}}};
  REQUIRE(text::request(shared).tools.size() == 2);
  REQUIRE(client.requests().size() == 0);
}

TEST_CASE("fails untyped input that has neither or both of prompt and messages", "[loop]") {
  testing::TestLLM client;
  const auto readFile = readFileTool();
  const std::string message = "Pass exactly one of `prompt` or `messages`, not both or neither";

  text::RequestInput neither;
  neither.model = languageModel();
  auto neitherOutcome = runAwaitable(runtime::generate(client.operations(), neither));
  REQUIRE(!neitherOutcome.hasValue());
  REQUIRE(std::get<schema::InvalidRequest>(neitherOutcome.error().reason).message == message);

  auto both = baseInput();
  both.messages = std::vector<text::MessageInput>{schema::user("Hi.")};
  both.tools = std::vector<text::ToolInput>{readFile};
  auto bothOutcome = runAwaitable(lazycode::util::runCollect(runtime::loop(client.operations(), both)));
  REQUIRE(!bothOutcome.hasValue());
  REQUIRE(std::get<schema::InvalidRequest>(bothOutcome.error().reason).message == message);

  text::RequestInput systemOnly;
  systemOnly.model = languageModel();
  systemOnly.system = Json("Be brief.");
  try {
    (void)text::request(systemOnly);
    FAIL("expected an invalid request");
  } catch (const schema::AIError &error) {
    REQUIRE(std::get<schema::InvalidRequest>(error.reason).message == message);
  }
  REQUIRE(client.requests().size() == 0);
}

TEST_CASE("folds a stream into one step whose finish carries the message and usage", "[loop]") {
  testing::TestLLM client;
  text::RequestInput input;
  input.model = languageModel();
  input.prompt = Json("Say hello.");
  client.push(testing::textWithUsage("Hello.", "text-1", 7));

  const auto events = runAwaitable(lazycode::util::runCollect(runtime::stream(client.operations(), input)));
  REQUIRE(events.hasValue());
  std::optional<schema::Finish> finish;
  for (const auto &event : events.value())
    if (const auto *found = std::get_if<schema::Finish>(&event)) finish = *found;
  REQUIRE(finish.has_value());
  REQUIRE(finish->message.has_value());
  REQUIRE(finish->message->content.size() == 1);
  REQUIRE(std::get<schema::TextPart>(finish->message->content[0]).text == "Hello.");
  REQUIRE(finish->usage->inputTokens == std::optional<double>(7));

  client.push(testing::textWithUsage("Hello.", "text-1", 7));
  auto collected = runAwaitable(runtime::collect(runtime::stream(client.operations(), input)));
  REQUIRE(collected.hasValue());
  const auto &result = collected.value();
  REQUIRE(schema::text(schema::Message(result.message)) == "Hello.");
  REQUIRE(result.steps.size() == 1);
  REQUIRE(result.messages.size() == 1);
  REQUIRE(result.messages[0] == schema::Message(result.steps[0].message));
  REQUIRE(result.message == result.steps[0].message);
  REQUIRE(result.steps[0].usage->inputTokens == std::optional<double>(7));
  REQUIRE(result.steps[0].finish.reason == schema::FinishReason::stop);
  REQUIRE(result.usage->inputTokens == std::optional<double>(7));
  REQUIRE(result.finish.reason == schema::FinishReason::stop);
}

TEST_CASE("folds a loop into its steps, one message per step and tool result, and the total usage", "[loop]") {
  testing::TestLLM client;
  schema::Usage firstUsage;
  firstUsage.inputTokens = 10;
  testing::CompleteOptions first;
  first.reason = schema::FinishReason::tool_calls;
  first.usage = firstUsage;
  schema::Usage secondUsage;
  secondUsage.inputTokens = 20;
  testing::CompleteOptions second;
  second.reason = schema::FinishReason::stop;
  second.usage = secondUsage;
  client.push(testing::complete(first, makeEvents(textStartEvent("text-1"), textDeltaEvent("text-1", "Reading."),
                                                  textEndEvent("text-1"),
                                                  toolCallEvent("call-1", "read_file", Json{{"path", "a.txt"}}))),
              testing::complete(second, makeEvents(textDeltaEvent("text-2", "The file says hello."))));
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFileTool()};
  auto collected = runAwaitable(runtime::collect(runtime::loop(client.operations(), input)));
  REQUIRE(collected.hasValue());
  const auto &result = collected.value();
  const auto requests = client.requests();
  REQUIRE(schema::text(schema::Message(result.message)) == "The file says hello.");
  REQUIRE(result.steps.size() == 2);
  REQUIRE(schema::text(schema::Message(result.steps[0].message)) == "Reading.");
  REQUIRE(schema::text(schema::Message(result.steps[1].message)) == "The file says hello.");
  REQUIRE(result.steps[0].usage->inputTokens == std::optional<double>(10));
  REQUIRE(result.steps[1].usage->inputTokens == std::optional<double>(20));
  REQUIRE(result.usage->inputTokens == std::optional<double>(30));
  REQUIRE(result.messages.size() == 3);
  REQUIRE(schema::role(result.messages[0]) == "assistant");
  REQUIRE(schema::role(result.messages[1]) == "tool");
  REQUIRE(schema::role(result.messages[2]) == "assistant");
  REQUIRE(result.messages[0] == requests[1].messages[1]);
  REQUIRE(result.messages[1] == requests[1].messages[2]);
}

TEST_CASE("gives each error result for unparseable tool input its call, as the loop sent it", "[loop]") {
  testing::TestLLM client;
  client.push(testing::toolCalls(makeEvents(toolInputErrorEvent("call-1", "read_file", "{\"path\": \"a.txt\""))),
              testing::text("Sorry.", "text-1"));
  auto input = baseInput();
  input.tools = std::vector<text::ToolInput>{readFileTool()};
  auto collected = runAwaitable(runtime::collect(runtime::loop(client.operations(), input)));
  REQUIRE(collected.hasValue());
  const auto &result = collected.value();
  const auto requests = client.requests();
  REQUIRE(result.messages.size() == 3);
  REQUIRE(schema::role(result.messages[0]) == "assistant");
  REQUIRE(schema::role(result.messages[1]) == "tool");
  REQUIRE(schema::role(result.messages[2]) == "assistant");
  const auto &assistant = std::get<schema::AssistantMessage>(result.messages[0]);
  REQUIRE(assistant.content.size() == 1);
  const auto &call = std::get<schema::ToolCallPart>(assistant.content[0]);
  REQUIRE(call.id == "call-1");
  REQUIRE(call.name == "read_file");
  REQUIRE(call.input == Json::object());
  REQUIRE(result.messages[0] == requests[1].messages[1]);
  REQUIRE(result.messages[1] == requests[1].messages[2]);
}

TEST_CASE("fails when the stream ends without a finish event", "[loop]") {
  schema::StepStart start;
  start.index = 0;
  auto outcome = runAwaitable(runtime::collect(
      lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(Events{schema::stream_event::stepStart(start)})));
  REQUIRE(!outcome.hasValue());
  REQUIRE(std::holds_alternative<schema::Provider>(outcome.error().reason));
  REQUIRE(std::get<schema::Provider>(outcome.error().reason).problem ==
          schema::ProviderProblem::incomplete_stream);
}

TEST_CASE("returns the answer alone", "[loop]") {
  testing::TestLLM client;
  client.push(testing::text("Hello.", "text-1"));
  text::RequestInput input;
  input.model = languageModel();
  input.prompt = Json("Say hello.");
  auto answer = runAwaitable(runtime::text(client.operations(), input));
  REQUIRE(answer.hasValue());
  REQUIRE(answer.value() == "Hello.");
}

TEST_CASE("rejects built requests and tools at runtime without sending", "[loop]") {
  testing::TestLLM client;
  const auto readFile = readFileTool();
  auto service = client.operations();
  text::RequestInput plain;
  plain.model = languageModel();
  plain.prompt = Json("Say hello.");
  const auto built = text::request(plain);
  text::RequestInput withTools = plain;
  withTools.tools = std::vector<text::ToolInput>{readFile};
  text::RequestInput spread = plain;
  spread.toolsProvided = true;
  text::RequestInput emptyTools = plain;
  emptyTools.toolsProvided = true;
  text::RequestInput choice = plain;
  choice.toolChoice = std::string("auto");
  schema::ToolChanges changes;
  changes.add.push_back(schema::ToolEntry(tool::definition(readFile)));
  const auto marker = schema::tools(changes);
  text::RequestInput messageMarker;
  messageMarker.model = languageModel();
  messageMarker.messages = std::vector<text::MessageInput>{marker, schema::user("Say hello.")};
  text::RequestInput jsonMarker;
  jsonMarker.model = languageModel();
  jsonMarker.messages = std::vector<text::MessageInput>{
      lazycode::schema::encodeValue<schema::Message>(marker), schema::user("Say hello.")};

  std::vector<schema::AIError> errors;
  auto check = [&](asio::awaitable<lazycode::Result<std::string, schema::AIError>> pending) {
    auto result = runAwaitable(std::move(pending));
    REQUIRE(!result.hasValue());
    errors.push_back(result.error());
  };
  check(runtime::text(service, built));
  check(runtime::text(service, withTools));
  check(runtime::text(service, spread));
  check(runtime::text(service, emptyTools));
  check(runtime::text(service, choice));
  check(runtime::text(service, messageMarker));
  check(runtime::text(service, jsonMarker));
  for (const auto &error : errors) {
    REQUIRE(std::holds_alternative<schema::InvalidRequest>(error.reason));
    REQUIRE(error.message().find("ai.generate") != std::string::npos);
  }
  REQUIRE(client.requests().size() == 0);
}

TEST_CASE("returns only a complete answer, even an empty one, and fails on any other stop", "[loop]") {
  testing::TestLLM client;
  auto service = client.operations();
  text::RequestInput input;
  input.model = languageModel();
  input.prompt = Json("Say hello.");
  std::vector<schema::StreamEvent> textEvents{textStartEvent("text-1"), textDeltaEvent("text-1", "Hello"),
                                              textEndEvent("text-1")};
  for (const std::string &answer : std::vector<std::string>{"Hello", ""}) {
    client.push(testing::complete(
        testing::CompleteOptions{schema::FinishReason::stop, std::nullopt, std::nullopt, std::nullopt, std::nullopt},
        answer.empty() ? Events{} : Events{textStartEvent("text-1"), textDeltaEvent("text-1", answer),
                                           textEndEvent("text-1")}));
    auto result = runAwaitable(runtime::text(service, input));
    REQUIRE(result.hasValue());
    REQUIRE(result.value() == answer);
  }
  struct FinishCase {
    schema::FinishReason reason;
    std::string raw;
  };
  const std::vector<FinishCase> finishes{{schema::FinishReason::length, "max_tokens"},
                                         {schema::FinishReason::content_filter, "content_filter"},
                                         {schema::FinishReason::content_filter, "refusal"},
                                         {schema::FinishReason::tool_calls, "tool_calls"},
                                         {schema::FinishReason::error, "ERROR"},
                                         {schema::FinishReason::unknown, "PAUSED"}};
  for (const auto &finish : finishes) {
    testing::CompleteOptions options;
    options.reason = finish.reason;
    options.raw = finish.raw;
    client.push(testing::complete(
        options, Events{textStartEvent("text-1"), textDeltaEvent("text-1", "Hel"), textEndEvent("text-1")}));
    auto result = runAwaitable(runtime::text(service, input));
    REQUIRE(!result.hasValue());
    REQUIRE(std::holds_alternative<schema::Incomplete>(result.error().reason));
    const auto &reason = std::get<schema::Incomplete>(result.error().reason);
    REQUIRE(reason.finish.reason == finish.reason);
    REQUIRE(reason.finish.raw == std::optional<std::string>(finish.raw));
    REQUIRE(result.error().partial ==
            std::optional<schema::PartialResponse>(schema::PartialResponse{"Hel"}));
    REQUIRE(!result.error().isRetryable());
    if (finish.raw == "refusal") REQUIRE(result.error().message() == "The model refused");
  }
  (void)textEvents;
}
