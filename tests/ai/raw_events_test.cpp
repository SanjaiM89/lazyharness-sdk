#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/protocols/anthropic_messages.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/client.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/transport/index.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/text.hpp"
#include "ai/text_runtime.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace anthropic_messages = lazycode::ai::protocols::anthropic_messages;
namespace client = lazycode::ai::route::client;
namespace executor = lazycode::ai::route::executor;
namespace model = lazycode::ai::model;
namespace route = lazycode::ai::route;
namespace runtime = lazycode::ai::text_runtime;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;
using Events = std::vector<schema::StreamEvent>;

const std::vector<Json> kFrames = {
    Json::parse(R"({"type":"message_start","message":{"usage":{"input_tokens":5}}})"),
    Json::parse(R"({"type":"content_block_start","index":0,"content_block":{"type":"text","text":""}})"),
    Json::parse(R"({"type":"future_event","detail":"unknown to the protocol"})"),
    Json::parse(R"({"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":"Hello"}})"),
    Json::parse(R"({"type":"content_block_stop","index":0})"),
    Json::parse(R"({"type":"message_delta","delta":{"stop_reason":"end_turn"},"usage":{"output_tokens":1}})"),
    Json::parse(R"({"type":"message_stop"})"),
    Json::parse(R"({"type":"ping"})"),
};

std::string sseBody(const std::vector<Json> &frames) {
  std::string body;
  for (const auto &frame : frames) body += "data: " + frame.dump() + "\n\n";
  body += "data: [DONE]\n\n";
  return body;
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

model::Model anthropicModel() {
  api::LanguageSettings patch;
  patch.baseURL = "https://api.anthropic.test/v1/";
  patch.auth = route::auth::header("x-api-key", "test");
  patch.metadataKey = "anthropic";
  const auto bound = api::withLanguage(anthropic_messages::api(), patch);
  model::Model out;
  out.kind = api::Kind::language;
  out.id = "claude-sonnet-4-5";
  out.provider = "anthropic";
  out.language = model::LanguageFields{.api = bound};
  return out;
}

text::RequestInput requestInput(bool includeRaw) {
  text::RequestInput input;
  input.model = anthropicModel();
  input.prompt = Json("Hi");
  input.includeRaw = includeRaw;
  return input;
}

Events collectProtocol(executor::Execute execute, const text::RequestInput &input) {
  const auto operations = client::textOperations(executor::Interface{std::move(execute)});
  auto events = runAwaitable(lazycode::util::runCollect(operations.stream(text::request(input), {})));
  REQUIRE(events.hasValue());
  return std::move(events).value();
}

std::vector<schema::StreamEvent> nonRaw(const Events &events) {
  std::vector<schema::StreamEvent> out;
  for (const auto &event : events)
    if (!std::holds_alternative<schema::RawEvent>(event)) out.push_back(event);
  return out;
}

}  // namespace

TEST_CASE("stream emits every frame before its own events only when requested", "[raw-events]") {
  const std::string body = sseBody(kFrames);
  const auto raw = collectProtocol(fixedExecute(body), requestInput(true));
  const auto plain = collectProtocol(fixedExecute(body), requestInput(false));

  std::vector<Json> rawData;
  std::vector<std::string> tags;
  for (const auto &event : raw) {
    if (const auto *item = std::get_if<schema::RawEvent>(&event)) {
      rawData.push_back(item->data);
      const auto type = item->data.value("type", std::string());
      tags.push_back("raw:" + type);
    } else {
      tags.push_back(std::string(schema::tag(event)));
    }
  }
  REQUIRE(rawData == kFrames);
  REQUIRE(tags == std::vector<std::string>{
                    "raw:message_start",
                    "raw:content_block_start",
                    "text-start",
                    "raw:future_event",
                    "raw:content_block_delta",
                    "text-delta",
                    "raw:content_block_stop",
                    "text-end",
                    "raw:message_delta",
                    "raw:message_stop",
                    "finish",
                    "raw:ping",
                });
  REQUIRE(nonRaw(raw) == plain);
  for (const auto &event : plain) REQUIRE(!std::holds_alternative<schema::RawEvent>(event));
}

TEST_CASE("generate ignores raw events", "[raw-events]") {
  const std::string body = sseBody(kFrames);
  const auto withRawService = client::textOperations(executor::Interface{fixedExecute(body)});
  const auto plainService = client::textOperations(executor::Interface{fixedExecute(body)});
  const auto withRaw = runAwaitable(runtime::generate(withRawService, requestInput(true)));
  const auto plain = runAwaitable(runtime::generate(plainService, requestInput(false)));
  REQUIRE(withRaw.hasValue());
  REQUIRE(plain.hasValue());
  REQUIRE(withRaw.value().message == plain.value().message);
  REQUIRE(withRaw.value().usage == plain.value().usage);
  REQUIRE(withRaw.value().finish == plain.value().finish);
  REQUIRE(schema::text(schema::Message(withRaw.value().message)) == "Hello");
}
