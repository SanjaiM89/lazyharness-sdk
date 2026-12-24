#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/provider.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/client.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/transport/index.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/testing.hpp"
#include "ai/text.hpp"
#include "ai/text_runtime.hpp"
#include "ai/tool.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace executor = lazycode::ai::route::executor;
namespace model = lazycode::ai::model;
namespace openai_chat = lazycode::ai::protocols::openai_chat;
namespace provider = lazycode::ai::provider;
namespace route = lazycode::ai::route;
namespace runtime = lazycode::ai::text_runtime;
namespace schema = lazycode::ai::schema;
namespace testing = lazycode::ai::testing;
namespace text = lazycode::ai::text;
namespace tool = lazycode::ai::tool;

using Json = lazycode::schema::Json;
using Outcome = lazycode::Result<Json, schema::ToolFailure>;

schema::AIError overloaded() {
  schema::Provider reason;
  reason.problem = schema::ProviderProblem::internal;
  reason.message = "Overloaded";
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
}

model::Model fixtureModel() {
  api::LanguageApi value;
  value.name = "chat-completions";
  value.wire = std::make_shared<api::LanguageWire>();
  model::Model out;
  out.kind = api::Kind::language;
  out.id = "fictional-model";
  out.provider = "fixture";
  out.language = model::LanguageFields{.api = value};
  return out;
}

testing::Response textThenFail(const schema::AIError &error) {
  schema::StepStart step;
  step.index = 0;
  schema::TextStart start;
  start.id = "text-0";
  schema::TextDelta delta;
  delta.id = "text-0";
  delta.text = "Partial answer";
  schema::StepFinish finish;
  finish.index = 0;
  finish.reason = schema::FinishReason::stop;
  schema::Usage usage;
  usage.inputTokens = 5;
  usage.nonCachedInputTokens = 5;
  usage.outputTokens = 2;
  finish.usage = usage;
  return testing::failAfter(error, {schema::stream_event::stepStart(step),
                                    schema::stream_event::textStart(start),
                                    schema::stream_event::textDelta(delta),
                                    schema::stream_event::stepFinish(finish)});
}

text::RequestInput baseInput() {
  text::RequestInput input;
  input.model = fixtureModel();
  input.prompt = Json("Hello");
  return input;
}

tool::Tool echoTool() {
  tool::Config config;
  config.name = "echo";
  config.description = "Echo a value.";
  config.input = Json{{"type", "object"},
                      {"properties", Json{{"value", Json{{"type", "string"}}}}},
                      {"required", Json::array({"value"})},
                      {"additionalProperties", false}};
  config.output = Json{{"type", "string"}};
  config.typed = true;
  config.execute = [](const Json &input, const tool::ExecuteContext &) -> asio::awaitable<Outcome> {
    co_return Outcome::ok(Json(input.at("value").get<std::string>()));
  };
  return tool::build(config);
}

model::Model openAiChatModel() {
  provider::Input declared;
  declared.id = "openai";
  declared.baseURL = api::BaseURL(std::string("https://api.openai.com/v1"));
  declared.auth = route::auth::apiKey({"OPENAI_API_KEY"});
  declared.apis.byKind[api::Kind::language] = {openai_chat::api()};
  auto factory = provider::make(declared);
  REQUIRE(factory);
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("test")};
  auto built = factory.value()(settings);
  REQUIRE(built);
  auto selected = built.value().language("gpt-4o-mini");
  REQUIRE(selected);
  return selected.value();
}

executor::Execute fixedExecute(std::string body) {
  return [body = std::move(body)](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                                  const executor::ExecuteOptions &)
             -> asio::awaitable<lazycode::Result<executor::HttpResponse, schema::AIError>> {
    executor::HttpResponse response;
    response.request = request;
    response.status = 200;
    response.headers["content-type"] = "text/event-stream";
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>({body});
    co_return lazycode::Result<executor::HttpResponse, schema::AIError>::ok(std::move(response));
  };
}

}  // namespace

TEST_CASE("generate keeps the output that arrived before a mid-stream failure", "[error-partial]") {
  testing::TestLLM client;
  client.push(textThenFail(overloaded()));
  const auto error = runAwaitable(runtime::generate(client.operations(), baseInput()));
  REQUIRE(!error.hasValue());
  REQUIRE(error.error().reason == schema::AIErrorReason{overloaded().reason});
  REQUIRE(error.error().partial.has_value());
  REQUIRE(error.error().partial->text == "Partial answer");
}

TEST_CASE("generate keeps the same error when the failure comes before any output", "[error-partial]") {
  testing::TestLLM client;
  schema::StepStart step;
  step.index = 0;
  client.push(testing::failAfter(overloaded(), {schema::stream_event::stepStart(step)}));
  const auto error = runAwaitable(runtime::generate(client.operations(), baseInput()));
  REQUIRE(!error.hasValue());
  REQUIRE(error.error().reason == overloaded().reason);
  REQUIRE(!error.error().partial.has_value());
}

TEST_CASE("stream keeps the output that arrived before a mid-stream failure", "[error-partial]") {
  testing::TestLLM client;
  client.push(textThenFail(overloaded()));
  const auto error = runAwaitable(lazycode::util::runCollect(runtime::stream(client.operations(), baseInput())));
  REQUIRE(!error.hasValue());
  REQUIRE(error.error().reason == schema::AIErrorReason{overloaded().reason});
  REQUIRE(error.error().partial.has_value());
  REQUIRE(error.error().partial->text == "Partial answer");
}

TEST_CASE("loop reports only the failed step as partial", "[error-partial]") {
  testing::TestLLM client;
  client.push(testing::toolCall("call-1", "echo", Json{{"value", "hi"}}));
  client.push(textThenFail(overloaded()));
  runtime::LoopInput input;
  input.model = fixtureModel();
  input.prompt = Json("Echo hi.");
  input.tools = std::vector<text::ToolInput>{echoTool()};
  const auto error = runAwaitable(lazycode::util::runCollect(runtime::loop(client.operations(), input)));
  REQUIRE(!error.hasValue());
  REQUIRE(error.error().partial.has_value());
  REQUIRE(error.error().partial->text == "Partial answer");
}

TEST_CASE("AIError encodes and decodes its partial", "[error-partial]") {
  schema::AIError error = overloaded();
  error.partial = schema::PartialResponse{.text = "Partial answer"};
  const Json json = lazycode::schema::encode<schema::AIError>(error);
  const auto decoded = lazycode::schema::decode<schema::AIError>(json);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().partial == error.partial);
}

TEST_CASE("rejects with the root-exported AIError carrying partial", "[error-partial]") {
  const std::string body =
      "data: {\"choices\":[{\"delta\":{\"content\":\"Partial answer\"}}]}\n\n"
      "data: {\"error\":{\"message\":\"Overloaded\"}}\n\n";
  const auto operations = client::textOperations(executor::Interface{fixedExecute(body)});
  text::RequestInput input;
  input.model = openAiChatModel();
  input.prompt = Json("Hello");
  const auto error = runAwaitable(runtime::generate(operations, input));
  REQUIRE(!error.hasValue());
  REQUIRE(error.error().partial.has_value());
  REQUIRE(error.error().partial->text == "Partial answer");
}
