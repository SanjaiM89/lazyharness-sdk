#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/route/client.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/framing.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/options.hpp"
#include "ai/text.hpp"
#include "ai/utils/json.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace endpoint = lazycode::ai::route::endpoint;
namespace executor = lazycode::ai::route::executor;
namespace model = lazycode::ai::model;
namespace route = lazycode::ai::route;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;
namespace transport = lazycode::ai::route::transport;

using Json = lazycode::schema::Json;

route::LanguageProtocol fakeProtocol() {
  route::LanguageProtocol protocol;
  protocol.id = "fake-protocol";
  protocol.body.from = [](const route::Request &) -> asio::awaitable<lazycode::Result<Json, schema::AIError>> {
    co_return lazycode::Result<Json, schema::AIError>::ok(Json::object());
  };
  protocol.stream.event = [](const std::string &frame) -> lazycode::Result<Json, schema::AIError> {
    try {
      return lazycode::Result<Json, schema::AIError>::ok(lazycode::ai::utils::json::decodeJson(frame));
    } catch (...) {
      return lazycode::Result<Json, schema::AIError>::err(
          lazycode::ai::protocols::shared::eventError("fake", "Invalid event", frame));
    }
  };
  protocol.stream.initial = [](const route::Request &) { return Json::object(); };
  protocol.stream.step = [](const Json &state, const Json &event)
      -> asio::awaitable<lazycode::Result<std::pair<Json, std::vector<schema::StreamEvent>>, schema::AIError>> {
    using Outcome = lazycode::Result<std::pair<Json, std::vector<schema::StreamEvent>>, schema::AIError>;
    std::vector<schema::StreamEvent> out;
    const std::string type = event.value("type", "");
    if (type == "text") {
      schema::TextDelta delta;
      delta.id = "t0";
      delta.text = event.value("text", "");
      out.push_back(std::move(delta));
    } else if (type == "finish") {
      schema::Finish finish;
      finish.reason = schema::FinishReason::stop;
      out.push_back(std::move(finish));
    } else if (type == "step-finish") {
      schema::StepFinish step;
      step.reason = schema::FinishReason::stop;
      step.index = 0;
      if (event.contains("usage")) {
        auto usage = lazycode::schema::decode<schema::Usage>(event["usage"]);
        if (usage) step.usage = std::move(usage).value();
      }
      out.push_back(std::move(step));
    } else if (type == "error") {
      co_return Outcome::err(lazycode::ai::protocols::shared::eventError("fake", "step failed", std::nullopt));
    } else if (type == "error-encoded") {
      co_return Outcome::err(
          lazycode::ai::protocols::shared::eventError("fake", "step failed", lazycode::ai::utils::json::encodeJson(event)));
    }
    Json next = state;
    if (event.value("emitHalt", false)) next["halt"] = true;
    co_return Outcome::ok(std::make_pair(std::move(next), std::move(out)));
  };
  protocol.stream.terminal = [](const Json &event) { return event.value("terminal", false); };
  protocol.stream.onHalt = [](const Json &state) -> asio::awaitable<lazycode::Result<std::vector<schema::StreamEvent>, schema::AIError>> {
    using Outcome = lazycode::Result<std::vector<schema::StreamEvent>, schema::AIError>;
    std::vector<schema::StreamEvent> out;
    if (state.value("halt", false)) {
      schema::Finish finish;
      finish.reason = schema::FinishReason::stop;
      out.push_back(std::move(finish));
    }
    co_return Outcome::ok(std::move(out));
  };
  return protocol;
}

struct FakeExecution {
  std::vector<std::string> frames;
  std::function<std::optional<std::string>(const std::string &)> body;
  std::function<Json(const std::string &)> raw;
  std::optional<schema::HttpContext> http;
  bool complete = true;
  std::shared_ptr<int> executes = std::make_shared<int>(0);
  std::shared_ptr<int> completes = std::make_shared<int>(0);
  bool failExecute = false;
  std::optional<schema::AIError> executeError;
};

api::LanguageApi fakeApi(route::LanguageProtocol protocol = fakeProtocol()) {
  route::HttpInput input;
  input.name = "fake-api";
  input.protocol = std::move(protocol);
  input.path = endpoint::path<route::WireJson, route::Request>(std::string("/v1/chat"));
  input.framing = route::framing::sse;
  auto built = route::http(std::move(input));
  built.host.baseURL = api::BaseURL(std::string("https://api.test/v1"));
  return built;
}

api::LanguageApi withFakeExecution(api::LanguageApi value, FakeExecution execution) {
  value.wire->transport.execute =
      [execution](transport::HttpPrepared<std::string>, const route::Request &,
                  transport::TransportRuntime,
                  const transport::TransportExecuteOptions &) -> asio::awaitable<
          lazycode::Result<transport::TransportExecution<std::string>, schema::AIError>> {
    using Outcome = lazycode::Result<transport::TransportExecution<std::string>, schema::AIError>;
    (*execution.executes) += 1;
    if (execution.failExecute && execution.executeError) co_return Outcome::err(*execution.executeError);
    transport::TransportExecution<std::string> out;
    out.frames =
        lazycode::util::fromArray<std::string, schema::AIError>(execution.frames);
    out.http = execution.http;
    if (execution.body) out.body = execution.body;
    if (execution.raw) out.raw = execution.raw;
    if (execution.complete) {
      out.complete = [count = execution.completes]() -> asio::awaitable<void> {
        (*count) += 1;
        co_return;
      };
    }
    co_return Outcome::ok(std::move(out));
  };
  return value;
}

model::Model fakeModel(api::LanguageApi value, std::string provider = "fake") {
  model::Model out;
  out.kind = api::Kind::language;
  out.id = "fake-model";
  out.provider = std::move(provider);
  out.language = model::LanguageFields{.api = std::move(value)};
  return out;
}

route::Request fakeRequest(const model::Model &value, bool includeRaw = false) {
  text::RequestInput input;
  input.model = value;
  input.prompt = Json("hi");
  input.includeRaw = includeRaw;
  return text::request(input);
}

struct DrainResult {
  std::vector<schema::StreamEvent> events;
  std::optional<schema::AIError> error;
};

DrainResult drain(client::EventStream stream) {
  DrainResult out;
  while (true) {
    auto item = runAwaitable(stream.next());
    if (!item) {
      out.error = std::move(item).error();
      break;
    }
    if (!item->has_value()) break;
    out.events.push_back(std::move(**item));
  }
  return out;
}

route::Request requestFor(const api::LanguageApi &value, bool includeRaw = false) {
  return fakeRequest(fakeModel(value), includeRaw);
}

schema::AIError errorAfter(const api::LanguageApi &value, FakeExecution execution,
                           const route::Request &request) {
  auto apiValue = withFakeExecution(value, std::move(execution));
  auto result = drain(client::streamPrepared(
      apiValue, std::optional<transport::HttpPrepared<std::string>>(transport::HttpPrepared<std::string>{}),
      request, transport::TransportRuntime{}));
  REQUIRE(result.error.has_value());
  return *result.error;
}

class FakeRun : public api::CustomRun {
 public:
  FakeRun(std::vector<schema::StreamEvent> events, std::shared_ptr<int> calls,
          std::shared_ptr<int> callsWithOptions = nullptr)
      : events_(std::move(events)), calls_(std::move(calls)), callsWithOptions_(std::move(callsWithOptions)) {}

  client::EventStream run(const route::Request &, const transport::TransportRuntime &,
                          const client::ExecuteOptions &options) const override {
    (*calls_) += 1;
    if (callsWithOptions_ && options.http) (*callsWithOptions_) += 1;
    return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(events_);
  }

 private:
  std::vector<schema::StreamEvent> events_;
  std::shared_ptr<int> calls_;
  std::shared_ptr<int> callsWithOptions_;
};

}  // namespace

TEST_CASE("streamPrepared stops at the protocol's terminal event and completes once", "[client-runtime]") {
  FakeExecution execution;
  execution.frames = {
      R"({"type":"text","text":"a"})",
      R"({"type":"finish","terminal":true})",
      R"({"type":"text","text":"never"})",
  };
  auto value = withFakeExecution(fakeApi(), execution);
  auto request = requestFor(value);
  auto result = drain(client::streamPrepared(
      value, std::optional<transport::HttpPrepared<std::string>>(transport::HttpPrepared<std::string>{}), request,
      transport::TransportRuntime{}));
  REQUIRE(!result.error.has_value());
  REQUIRE(result.events.size() == 2);
  REQUIRE(schema::tag(result.events[0]) == "text-delta");
  REQUIRE(std::get<schema::TextDelta>(result.events[0]).text == "a");
  REQUIRE(schema::tag(result.events[1]) == "finish");
  REQUIRE(*execution.executes == 1);
  REQUIRE(*execution.completes == 1);
}

TEST_CASE("streamPrepared runs onHalt after parsed events and requires a finish", "[client-runtime]") {
  FakeExecution execution;
  execution.frames = {R"({"type":"text","text":"a","emitHalt":true})"};
  auto value = withFakeExecution(fakeApi(), execution);
  auto request = requestFor(value);
  auto result = drain(client::streamPrepared(
      value, std::optional<transport::HttpPrepared<std::string>>(transport::HttpPrepared<std::string>{}), request,
      transport::TransportRuntime{}));
  REQUIRE(!result.error.has_value());
  REQUIRE(result.events.size() == 2);
  REQUIRE(schema::tag(result.events[0]) == "text-delta");
  REQUIRE(schema::tag(result.events[1]) == "finish");
  REQUIRE(*execution.completes == 1);
}

TEST_CASE("streamPrepared fails an unfinished stream and does not complete it", "[client-runtime]") {
  FakeExecution execution;
  execution.frames = {R"({"type":"text","text":"a"})"};
  auto value = withFakeExecution(fakeApi(), execution);
  auto request = requestFor(value);
  auto result = drain(client::streamPrepared(
      value, std::optional<transport::HttpPrepared<std::string>>(transport::HttpPrepared<std::string>{}), request,
      transport::TransportRuntime{}));
  REQUIRE(result.error.has_value());
  REQUIRE(std::holds_alternative<schema::Provider>(result.error->reason));
  REQUIRE(std::get<schema::Provider>(result.error->reason).problem == schema::ProviderProblem::incomplete_stream);
  REQUIRE(*execution.completes == 0);
}

TEST_CASE("streamPrepared rejects events after finish but permits raw frames", "[client-runtime]") {
  FakeExecution execution;
  execution.frames = {R"({"type":"finish"})", R"({"type":"text","text":"late"})"};
  auto value = withFakeExecution(fakeApi(), execution);
  auto request = requestFor(value);
  auto result = drain(client::streamPrepared(
      value, std::optional<transport::HttpPrepared<std::string>>(transport::HttpPrepared<std::string>{}), request,
      transport::TransportRuntime{}));
  REQUIRE(result.error.has_value());
  REQUIRE(std::holds_alternative<schema::InvalidOutput>(result.error->reason));
  REQUIRE(result.error->message() == "Provider emitted text-delta after the terminal event");
  REQUIRE(*execution.completes == 0);

  FakeExecution rawExecution;
  rawExecution.frames = {R"({"type":"finish"})", R"({"type":"ignored"})"};
  auto rawValue = withFakeExecution(fakeApi(), rawExecution);
  auto rawRequest = requestFor(rawValue, true);
  auto rawResult = drain(client::streamPrepared(
      rawValue, std::optional<transport::HttpPrepared<std::string>>(transport::HttpPrepared<std::string>{}),
      rawRequest, transport::TransportRuntime{}));
  REQUIRE(!rawResult.error.has_value());
  REQUIRE(rawResult.events.size() == 3);
  REQUIRE(schema::tag(rawResult.events[0]) == "raw");
  REQUIRE(schema::tag(rawResult.events[1]) == "finish");
  REQUIRE(schema::tag(rawResult.events[2]) == "raw");
  REQUIRE(*rawExecution.completes == 1);
}

TEST_CASE("streamPrepared emits raw frames before parsed events", "[client-runtime]") {
  FakeExecution finished;
  finished.frames = {R"({"type":"text","text":"Hi"})", R"({"type":"finish"})"};
  finished.raw = [](const std::string &frame) { return Json{{"wire", frame}}; };
  auto finishedValue = withFakeExecution(fakeApi(), finished);
  auto finishedRequest = requestFor(finishedValue, true);
  auto ordered = drain(client::streamPrepared(
      finishedValue,
      std::optional<transport::HttpPrepared<std::string>>(transport::HttpPrepared<std::string>{}),
      finishedRequest, transport::TransportRuntime{}));
  REQUIRE(!ordered.error.has_value());
  REQUIRE(ordered.events.size() == 4);
  REQUIRE(schema::tag(ordered.events[0]) == "raw");
  REQUIRE(schema::tag(ordered.events[1]) == "text-delta");
  REQUIRE(schema::tag(ordered.events[2]) == "raw");
  REQUIRE(schema::tag(ordered.events[3]) == "finish");
  REQUIRE(std::get<schema::RawEvent>(ordered.events[0]).data["wire"] ==
          Json(R"({"type":"text","text":"Hi"})"));
}

TEST_CASE("streamPrepared wraps decode errors with the api route and frame body", "[client-runtime]") {
  auto value = fakeApi();
  auto request = requestFor(value);
  FakeExecution execution;
  execution.frames = {"not-json"};
  auto error = errorAfter(value, execution, request);
  REQUIRE(std::holds_alternative<schema::InvalidOutput>(error.reason));
  const auto &reason = std::get<schema::InvalidOutput>(error.reason);
  REQUIRE(reason.message == "Invalid fake/fake-api stream event");
  REQUIRE(reason.route == "fake-api");
  REQUIRE(reason.body == "not-json");
}

TEST_CASE("streamPrepared maps step error fallbacks through the framing body", "[client-runtime]") {
  auto value = fakeApi();
  auto request = requestFor(value);
  FakeExecution execution;
  execution.frames = {R"({"type":"error"})"};
  execution.body = [](const std::string &) -> std::optional<std::string> { return "mapped body"; };
  auto error = errorAfter(value, execution, request);
  REQUIRE(std::holds_alternative<schema::InvalidOutput>(error.reason));
  REQUIRE(error.message() == "step failed");
  REQUIRE(std::get<schema::InvalidOutput>(error.reason).body == "mapped body");

  FakeExecution encoded;
  encoded.frames = {R"({"type":"error-encoded"})"};
  encoded.body = [](const std::string &) -> std::optional<std::string> { return "mapped body"; };
  auto encodedError = errorAfter(value, encoded, request);
  REQUIRE(std::get<schema::InvalidOutput>(encodedError.reason).body == "mapped body");
}

TEST_CASE("streamPrepared attaches HTTP context to stream failures that lack one", "[client-runtime]") {
  auto value = fakeApi();
  auto request = requestFor(value);
  schema::HttpContext context{"https://api.test/v1", 200, {{"x-test", "1"}}};
  FakeExecution execution;
  execution.frames = {R"({"type":"text","text":"a"})"};
  execution.http = context;
  auto error = errorAfter(value, execution, request);
  REQUIRE(std::holds_alternative<schema::Provider>(error.reason));
  REQUIRE(schema::http(error.reason) == context);
}

TEST_CASE("streamRequestWith prices usage when the provider reports no charge", "[client-runtime]") {
  FakeExecution execution;
  execution.frames = {
      R"({"type":"step-finish","usage":{"inputTokens":1000000,"outputTokens":500000}})",
      R"({"type":"finish"})",
  };
  auto value = withFakeExecution(fakeApi(), execution);
  auto modelValue = fakeModel(value);
  schema::Cost cost;
  schema::ModalityCost textCost;
  schema::InputPrices inputPrice;
  inputPrice.price = 1;
  schema::OutputPrices outputPrice;
  outputPrice.price = 2;
  textCost.input = inputPrice;
  textCost.output = outputPrice;
  cost.text = textCost;
  modelValue.language->cost = cost;
  auto request = fakeRequest(modelValue);

  auto result = drain(client::streamRequestWith(transport::TransportRuntime{}, request));
  REQUIRE(!result.error.has_value());
  REQUIRE(result.events.size() == 2);
  const auto &step = std::get<schema::StepFinish>(result.events[0]);
  REQUIRE(step.usage.has_value());
  REQUIRE(step.usage->cost.has_value());
  REQUIRE(step.usage->cost->usd == 2.0);
  REQUIRE(step.usage->cost->source == schema::Usage::Cost::Source::estimate);
  REQUIRE(*execution.completes == 1);
}

TEST_CASE("streamRequestWith keeps a provider's reported charge", "[client-runtime]") {
  FakeExecution execution;
  execution.frames = {
      R"({"type":"step-finish","usage":{"inputTokens":1000000,"outputTokens":500000,"cost":{"usd":9,"source":"provider"}}})",
      R"({"type":"finish"})",
  };
  auto value = withFakeExecution(fakeApi(), execution);
  auto modelValue = fakeModel(value);
  schema::Cost cost;
  schema::ModalityCost textCost;
  schema::InputPrices inputPrice;
  inputPrice.price = 1;
  textCost.input = inputPrice;
  cost.text = textCost;
  modelValue.language->cost = cost;
  auto request = fakeRequest(modelValue);

  auto result = drain(client::streamRequestWith(transport::TransportRuntime{}, request));
  REQUIRE(!result.error.has_value());
  const auto &step = std::get<schema::StepFinish>(result.events[0]);
  REQUIRE(step.usage->cost->usd == 9.0);
  REQUIRE(step.usage->cost->source == schema::Usage::Cost::Source::provider);
}

TEST_CASE("streamRequestWith runs a custom API with the caller's middleware", "[client-runtime]") {
  auto calls = std::make_shared<int>(0);
  auto optioned = std::make_shared<int>(0);
  auto custom = api::LanguageApi{};
  custom.name = "echo";
  custom.run = std::make_shared<FakeRun>(
      std::vector<schema::StreamEvent>{
          schema::TextDelta{"t0", "Hi", std::nullopt},
          schema::Finish{schema::FinishDetails{schema::FinishReason::stop, std::nullopt, std::nullopt}, std::nullopt,
                         std::nullopt, std::nullopt},
      },
      calls, optioned);
  auto modelValue = fakeModel(custom, "local");
  auto request = fakeRequest(modelValue);
  client::StreamOptions options;
  options.http = executor::HttpMiddleware([](const executor::HttpRequest &req,
                                             const executor::HttpHandler &handler) {
    return handler(req);
  });
  auto result = drain(client::streamRequestWith(transport::TransportRuntime{}, request, options));
  REQUIRE(!result.error.has_value());
  REQUIRE(result.events.size() == 2);
  REQUIRE(*calls == 1);
  REQUIRE(*optioned == 1);

  auto unfinishedCalls = std::make_shared<int>(0);
  auto unfinished = api::LanguageApi{};
  unfinished.name = "unfinished";
  unfinished.run = std::make_shared<FakeRun>(std::vector<schema::StreamEvent>{
      schema::TextDelta{"t0", "x", std::nullopt}}, unfinishedCalls);
  auto unfinishedModel = fakeModel(unfinished, "local");
  auto unfinishedResult = drain(client::streamRequestWith(
      transport::TransportRuntime{}, fakeRequest(unfinishedModel)));
  REQUIRE(unfinishedResult.error.has_value());
  REQUIRE(std::holds_alternative<schema::Provider>(unfinishedResult.error->reason));
  REQUIRE(std::get<schema::Provider>(unfinishedResult.error->reason).problem ==
          schema::ProviderProblem::incomplete_stream);
}

TEST_CASE("generateWith folds events and attaches partial output on failure", "[client-runtime]") {
  auto request = route::Request{};
  auto options = client::StreamOptions{};

  auto success = [](const route::Request &, const client::StreamOptions &) {
    return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(std::vector<schema::StreamEvent>{
        schema::TextDelta{"t0", "Hi", std::nullopt},
        schema::Finish{schema::FinishDetails{schema::FinishReason::stop, std::nullopt, std::nullopt}, std::nullopt,
                       std::nullopt, std::nullopt},
    });
  };
  auto response = runAwaitable(client::generateWith(success, request, options));
  REQUIRE(response);
  REQUIRE(response.value().finish.reason == schema::FinishReason::stop);
  REQUIRE(response.value().message.content.size() == 1);
  REQUIRE(std::get<schema::TextPart>(response.value().message.content[0]).text == "Hi");

  auto failing = [](const route::Request &, const client::StreamOptions &) {
    auto index = std::make_shared<std::size_t>(0);
    auto events = std::make_shared<std::vector<schema::StreamEvent>>(std::vector<schema::StreamEvent>{
        schema::TextDelta{"t0", "partial", std::nullopt}});
    return client::EventStream([index, events]() -> asio::awaitable<client::EventStream::Item> {
      if (*index < events->size()) co_return client::EventStream::Item::ok((*events)[(*index)++]);
      co_return client::EventStream::Item::err(executor::incompleteStreamError("boom"));
    });
  };
  auto failure = runAwaitable(client::generateWith(failing, request, options));
  REQUIRE(!failure);
  REQUIRE(failure.error().message() == "boom");
  REQUIRE(failure.error().partial.has_value());
  REQUIRE(failure.error().partial->text == "partial");

  auto unfinished = [](const route::Request &, const client::StreamOptions &) {
    return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(std::vector<schema::StreamEvent>{
        schema::TextDelta{"t0", "partial", std::nullopt}});
  };
  auto missing = runAwaitable(client::generateWith(unfinished, request, options));
  REQUIRE(!missing);
  REQUIRE(std::holds_alternative<schema::Provider>(missing.error().reason));
  REQUIRE(std::get<schema::Provider>(missing.error().reason).problem ==
          schema::ProviderProblem::incomplete_stream);
  REQUIRE(missing.error().partial.has_value());
  REQUIRE(missing.error().partial->text == "partial");
}

TEST_CASE("textOperations exposes stream and generate over an executor", "[client-runtime]") {
  int calls = 0;
  executor::Interface http;
  http.execute = [&calls](const executor::HttpRequest &,
                          const executor::HttpMiddleware &,
                          const executor::ExecuteOptions &)
      -> asio::awaitable<lazycode::Result<executor::HttpResponse, schema::AIError>> {
    using Outcome = lazycode::Result<executor::HttpResponse, schema::AIError>;
    ++calls;
    // A successful response with no body; the built-in protocol will end the
    // stream without a finish and report an incomplete stream.
    executor::HttpResponse response;
    response.status = 200;
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>(std::vector<std::string>{});
    co_return Outcome::ok(std::move(response));
  };
  auto ops = client::textOperations(http);
  REQUIRE(static_cast<bool>(ops.stream));
  REQUIRE(static_cast<bool>(ops.generate));
  auto value = fakeApi();
  auto request = requestFor(value);
  auto result = drain(ops.stream(request, client::StreamOptions{}));
  REQUIRE(result.error.has_value());
  REQUIRE(calls == 1);
}
