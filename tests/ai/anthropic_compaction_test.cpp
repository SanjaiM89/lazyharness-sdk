#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/providers/anthropic.hpp"
#include "ai/route/client.hpp"
#include "ai/route/executor.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/text.hpp"
#include "ai/text_runtime.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

namespace client = lazycode::ai::route::client;
namespace executor = lazycode::ai::route::executor;
namespace model = lazycode::ai::model;
namespace provider = lazycode::ai::provider;
namespace providers = lazycode::ai::providers;
namespace runtime = lazycode::ai::text_runtime;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;

std::string sseBody(const std::vector<Json> &frames) {
  std::string body;
  for (const auto &frame : frames) body += "data: " + frame.dump() + "\n\n";
  body += "data: [DONE]\n\n";
  return body;
}

struct FakeExecutor {
  struct State {
    std::string body;
    std::vector<executor::HttpRequest> calls;
  };

  std::shared_ptr<State> state;

  explicit FakeExecutor(std::string responseBody)
      : state(std::make_shared<State>(State{std::move(responseBody), {}})) {}

  executor::Execute create() const {
    auto shared = state;
    return [shared](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                    const executor::ExecuteOptions &)
               -> asio::awaitable<lazycode::Result<executor::HttpResponse, schema::AIError>> {
      shared->calls.push_back(request);
      executor::HttpResponse response;
      response.request = request;
      response.status = 200;
      response.headers["content-type"] = "text/event-stream";
      response.stream = lazycode::util::fromArray<std::string, schema::AIError>({shared->body});
      co_return lazycode::Result<executor::HttpResponse, schema::AIError>::ok(std::move(response));
    };
  }
};

model::Model modelFor(const std::string &providerID) {
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("test")};
  auto built = providers::anthropic::model("claude-opus-4-6", settings);
  REQUIRE(built.hasValue());
  model::Model out = std::move(built).value();
  out.provider = providerID;
  return out;
}

text::RequestInput promptInput(const std::string &providerID = "anthropic") {
  text::RequestInput input;
  input.model = modelFor(providerID);
  input.prompt = Json("hello");
  return input;
}

client::TextOperations operationsFor(const FakeExecutor &fake) {
  return client::textOperations(executor::Interface{fake.create()});
}

schema::TextResponse generateOk(const FakeExecutor &fake, const text::RequestInput &input) {
  auto service = operationsFor(fake);
  auto result = runAwaitable(runtime::generate(service, input));
  REQUIRE(result.hasValue());
  return std::move(result).value();
}

void expectUsage(const schema::Usage &usage, std::optional<double> inputTokens,
                 std::optional<double> outputTokens, std::optional<double> totalTokens,
                 std::optional<double> contextTokens) {
  REQUIRE(usage.inputTokens == inputTokens);
  REQUIRE(usage.outputTokens == outputTokens);
  REQUIRE(usage.totalTokens == totalTokens);
  REQUIRE(usage.contextTokens == contextTokens);
}

void expectFallbackUsage(const schema::Usage &usage) {
  REQUIRE(usage.inputTokens == std::optional<double>(180650));
  REQUIRE(usage.nonCachedInputTokens == std::optional<double>(150));
  REQUIRE(usage.cacheReadInputTokens == std::optional<double>(180000));
  REQUIRE(usage.cacheWriteInputTokens == std::optional<double>(500));
  REQUIRE(usage.outputTokens == std::optional<double>(220));
  REQUIRE(usage.totalTokens == std::optional<double>(180870));
  REQUIRE(usage.contextTokens == std::optional<double>(90050));
}

void runReplay(const std::string &providerID, std::optional<std::string> summary) {
  const Json block = summary ? Json{{"type", "compaction"}, {"content", *summary}}
                             : Json{{"type", "compaction"}, {"content", nullptr}};
  const Json compaction_delta_content = summary ? Json(*summary) : Json(nullptr);
  const Json frames = Json::array({
      Json{{"type", "message_start"},
           {"message", {{"usage", {{"input_tokens", 50000}, {"output_tokens", 0}}}}}},
      Json{{"type", "content_block_start"},
           {"index", 0},
           {"content_block", {{"type", "compaction"}, {"content", nullptr}}}},
      Json{{"type", "content_block_delta"},
           {"index", 0},
           {"delta", {{"type", "compaction_delta"}, {"content", compaction_delta_content}}}},
      Json{{"type", "content_block_stop"}, {"index", 0}},
      Json{{"type", "message_delta"},
           {"delta", {{"stop_reason", "compaction"}}},
           {"usage",
            {{"input_tokens", 1000},
             {"output_tokens", 5},
             {"iterations", Json::array({
                                Json{{"type", "compaction"},
                                     {"input_tokens", 50000},
                                     {"output_tokens", 1000},
                                     {"cache_read_input_tokens", 10}},
                                Json{{"type", "message"},
                                     {"input_tokens", 1000},
                                     {"output_tokens", 5}},
                            })}}}},
      Json{{"type", "message_stop"}},
  });
  std::vector<Json> frameList;
  for (const auto &frame : frames) frameList.push_back(frame);
  FakeExecutor fake(sseBody(frameList));
  auto service = operationsFor(fake);

  text::RequestInput input = promptInput(providerID);
  input.http = schema::RequestHttpOptions{};
  input.http->headers = std::map<std::string, std::string>{{"anthropic-beta", "existing-beta"}};
  input.native = Json{
      {"contextManagement",
       {{"edits", Json::array({Json{{"type", "compact_20260112"},
                                    {"trigger", {{"type", "input_tokens"}, {"value", 50000}}},
                                    {"pauseAfterCompaction", true}}})}}}};
  const auto request = text::request(input);

  auto firstResult = runAwaitable(runtime::generate(service, request));
  REQUIRE(firstResult.hasValue());
  const auto first = std::move(firstResult).value();

  REQUIRE(fake.state->calls.size() == 1);
  const auto &firstCall = fake.state->calls[0];
  REQUIRE(firstCall.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,compact-2026-01-12");
  REQUIRE(firstCall.body.has_value());
  const Json firstBody = Json::parse(*firstCall.body);
  REQUIRE(firstBody.at("messages").size() == 1);
  REQUIRE(firstBody.at("context_management").at("edits") ==
          Json::array({Json{{"type", "compact_20260112"},
                            {"trigger", {{"type", "input_tokens"}, {"value", 50000}}},
                            {"pause_after_compaction", true}}}));

  REQUIRE(first.finish.raw == std::optional<std::string>("compaction"));
  REQUIRE(first.message.content.size() == 1);
  const auto *compaction = std::get_if<schema::CompactionPart>(&first.message.content[0]);
  REQUIRE(compaction != nullptr);
  const auto *part = std::get_if<schema::SummaryCompactionPart>(compaction);
  REQUIRE(part != nullptr);
  REQUIRE(part->provider == providerID);
  REQUIRE(part->text == summary);
  REQUIRE(schema::text(schema::Message(first.message)).empty());
  REQUIRE(first.usage.has_value());
  REQUIRE(first.usage->inputTokens == std::optional<double>(51010));
  REQUIRE(first.usage->outputTokens == std::optional<double>(1005));
  REQUIRE(first.usage->totalTokens == std::optional<double>(52015));
  REQUIRE(first.usage->contextTokens == std::optional<double>(1000));

  const Json encoded = lazycode::schema::encode(schema::Message(first.message));
  auto decoded = lazycode::schema::decode<schema::Message>(encoded);
  REQUIRE(decoded.hasValue());

  auto second = request;
  second.native = schema::NativeOptions(Json::object());
  second.messages.push_back(std::move(decoded).value());
  second.messages.push_back(schema::user("continue"));
  auto secondResult = runAwaitable(runtime::generate(service, second));
  REQUIRE(secondResult.hasValue());

  REQUIRE(fake.state->calls.size() == 2);
  const auto &secondCall = fake.state->calls[1];
  REQUIRE(secondCall.headers.at("anthropic-beta") ==
          "existing-beta,interleaved-thinking-2025-05-14,compact-2026-01-12");
  REQUIRE(secondCall.body.has_value());
  const Json secondBody = Json::parse(*secondCall.body);
  REQUIRE(secondBody.at("messages").size() > 1);
  REQUIRE(secondBody.at("messages")[1].at("content") == Json::array({block}));
  REQUIRE(!secondBody.contains("context_management"));
}

void runMalformed(const std::vector<Json> &events) {
  FakeExecutor fake(sseBody(events));
  auto service = operationsFor(fake);
  const auto request = text::request(promptInput());
  auto result = runAwaitable(runtime::generate(service, request));
  REQUIRE(!result.hasValue());
  const auto &error = result.error();
  REQUIRE(std::holds_alternative<schema::InvalidOutput>(error.reason));
  const auto http = schema::http(error.reason);
  REQUIRE(http.has_value());
  REQUIRE(http->status == 200);
}

}  // namespace

TEST_CASE("empty iterations fall back to top-level usage", "[anthropic-compaction]") {
  const Json usage =
      Json{{"input_tokens", 2},
           {"output_tokens", 3},
           {"cache_read_input_tokens", nullptr},
           {"iterations", Json::array()}};
  const auto frames = std::vector<Json>{
      Json{{"type", "message_start"}, {"message", {{"usage", usage}}}},
      Json{{"type", "message_delta"}, {"delta", {{"stop_reason", "end_turn"}}}},
      Json{{"type", "message_stop"}},
  };
  FakeExecutor fake(sseBody(frames));
  const auto response = generateOk(fake, promptInput());
  REQUIRE(response.usage.has_value());
  expectUsage(*response.usage, 2, 3, 5, std::nullopt);
}

TEST_CASE("compaction-only usage has no post-compaction context size", "[anthropic-compaction]") {
  const Json usage = Json{
      {"input_tokens", 0},
      {"output_tokens", 0},
      {"iterations",
       Json::array({Json{{"type", "compaction"},
                         {"input_tokens", 7},
                         {"cache_read_input_tokens", 3},
                         {"output_tokens", 2}}})}};
  const auto frames = std::vector<Json>{
      Json{{"type", "message_start"}, {"message", {{"usage", usage}}}},
      Json{{"type", "message_delta"}, {"delta", {{"stop_reason", "end_turn"}}}},
      Json{{"type", "message_stop"}},
  };
  FakeExecutor fake(sseBody(frames));
  const auto response = generateOk(fake, promptInput());
  REQUIRE(response.usage.has_value());
  expectUsage(*response.usage, 10, 2, 12, std::nullopt);
}

TEST_CASE("partially reported iterations preserve known totals", "[anthropic-compaction]") {
  const Json usage = Json{
      {"iterations",
       Json::array({Json{{"type", "compaction"},
                         {"input_tokens", 7},
                         {"cache_creation_input_tokens", 2}},
                    Json{{"type", "message"}, {"output_tokens", 3}}})}};
  const auto frames = std::vector<Json>{
      Json{{"type", "message_start"}, {"message", {{"usage", usage}}}},
      Json{{"type", "message_delta"}, {"delta", {{"stop_reason", "end_turn"}}}},
      Json{{"type", "message_stop"}},
  };
  FakeExecutor fake(sseBody(frames));
  const auto response = generateOk(fake, promptInput());
  REQUIRE(response.usage.has_value());
  expectUsage(*response.usage, 9, 3, 12, std::nullopt);
}

TEST_CASE("missing counters remain unknown rather than zero", "[anthropic-compaction]") {
  const Json usage = Json{{"iterations", Json::array({Json{{"type", "message"}}})}};
  const auto frames = std::vector<Json>{
      Json{{"type", "message_start"}, {"message", {{"usage", usage}}}},
      Json{{"type", "message_delta"}, {"delta", {{"stop_reason", "end_turn"}}}},
      Json{{"type", "message_stop"}},
  };
  FakeExecutor fake(sseBody(frames));
  const auto response = generateOk(fake, promptInput());
  REQUIRE(response.usage.has_value());
  expectUsage(*response.usage, std::nullopt, std::nullopt, std::nullopt, std::nullopt);
}

TEST_CASE("server-side fallback keeps billed totals and reports answering attempt contextTokens",
          "[anthropic-compaction]") {
  const Json usage = Json{
      {"input_tokens", 150},
      {"output_tokens", 220},
      {"cache_read_input_tokens", 180000},
      {"cache_creation_input_tokens", 500},
      {"iterations",
       Json::array({Json{{"type", "message"},
                         {"input_tokens", 100},
                         {"cache_read_input_tokens", 90000},
                         {"cache_creation_input_tokens", 500},
                         {"output_tokens", 20}},
                    Json{{"type", "fallback_message"},
                         {"input_tokens", 50},
                         {"cache_read_input_tokens", 90000},
                         {"cache_creation_input_tokens", 0},
                         {"output_tokens", 200}}})}};
  const auto frames = std::vector<Json>{
      Json{{"type", "message_start"}, {"message", {{"usage", usage}}}},
      Json{{"type", "message_delta"}, {"delta", {{"stop_reason", "end_turn"}}}},
      Json{{"type", "message_stop"}},
  };
  FakeExecutor fake(sseBody(frames));
  const auto response = generateOk(fake, promptInput());
  REQUIRE(response.usage.has_value());
  expectFallbackUsage(*response.usage);
}

TEST_CASE("streaming server-side fallback merges message_start usage with message_delta iterations",
          "[anthropic-compaction]") {
  const Json streamingUsage = Json{
      {"input_tokens", 150},
      {"output_tokens", 220},
      {"cache_read_input_tokens", 180000},
      {"cache_creation_input_tokens", 500},
      {"iterations",
       Json::array({Json{{"type", "message"},
                         {"input_tokens", 100},
                         {"cache_read_input_tokens", 90000},
                         {"cache_creation_input_tokens", 500},
                         {"output_tokens", 20}},
                    Json{{"type", "fallback_message"},
                         {"input_tokens", 50},
                         {"cache_read_input_tokens", 90000},
                         {"cache_creation_input_tokens", 0},
                         {"output_tokens", 200}}})}};
  const std::vector<Json> frames = {
      Json{{"type", "message_start"},
           {"message",
            {{"usage",
              {{"input_tokens", 100},
               {"cache_read_input_tokens", 90000},
               {"cache_creation_input_tokens", 500},
               {"output_tokens", 0}}}}}},
      Json{{"type", "message_delta"},
           {"delta", {{"stop_reason", "end_turn"}}},
           {"usage", streamingUsage}},
      Json{{"type", "message_stop"}},
  };
  FakeExecutor fake(sseBody(frames));
  const auto response = generateOk(fake, promptInput());
  REQUIRE(response.usage.has_value());
  expectFallbackUsage(*response.usage);
}

TEST_CASE("anthropic replays successful compaction with billing and context usage",
          "[anthropic-compaction]") {
  runReplay("anthropic", std::string("Summary of the conversation"));
}

TEST_CASE("anthropic replays failed compaction with billing and context usage",
          "[anthropic-compaction]") {
  runReplay("anthropic", std::nullopt);
}

TEST_CASE("google-vertex replays successful compaction with billing and context usage",
          "[anthropic-compaction]") {
  runReplay("google-vertex", std::string("Summary of the conversation"));
}

TEST_CASE("google-vertex replays failed compaction with billing and context usage",
          "[anthropic-compaction]") {
  runReplay("google-vertex", std::nullopt);
}

TEST_CASE(
    "rejects malformed compaction lifecycle: "
    "[{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"compaction\","
    "\"content\":42}}]",
    "[anthropic-compaction]") {
  runMalformed({Json{{"type", "content_block_start"},
                     {"index", 0},
                     {"content_block", {{"type", "compaction"}, {"content", 42}}}}});
}

TEST_CASE(
    "rejects malformed compaction lifecycle: "
    "[{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"compaction_delta\","
    "\"content\":\"no start\"}}]",
    "[anthropic-compaction]") {
  runMalformed({Json{{"type", "content_block_delta"},
                     {"index", 0},
                     {"delta", {{"type", "compaction_delta"}, {"content", "no start"}}}}});
}

TEST_CASE(
    "rejects malformed compaction lifecycle: "
    "[{\"type\":\"content_block_start\",\"index\":0,\"content_block\":{\"type\":\"compaction\","
    "\"content\":null}},{\"type\":\"message_stop\"}]",
    "[anthropic-compaction]") {
  runMalformed({
      Json{{"type", "content_block_start"},
           {"index", 0},
           {"content_block", {{"type", "compaction"}, {"content", nullptr}}}},
      Json{{"type", "message_stop"}},
  });
}
