#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstdlib>
#include <stdexcept>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/api_make.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/client.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/route/transport/index.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/text.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace api_make = lazycode::ai::api_make;
namespace client = lazycode::ai::route::client;
namespace executor = lazycode::ai::route::executor;
namespace model = lazycode::ai::model;
namespace provider = lazycode::ai::provider;
namespace route = lazycode::ai::route;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;
namespace transport = lazycode::ai::route::transport;

using Json = lazycode::schema::Json;
using Events = std::vector<schema::StreamEvent>;

schema::TextDelta delta(const std::string &id, const std::string &value) {
  schema::TextDelta out;
  out.id = id;
  out.text = value;
  return out;
}

schema::Finish finishStop() {
  schema::Finish out;
  out.reason = schema::FinishReason::stop;
  return out;
}

model::Model customModel(const api::LanguageApi &apiValue, std::string providerID = "local",
                         std::string modelID = "echo-1",
                         lazycode::ai::auth_source::Source auth = {}) {
  model::Model out;
  out.kind = api::Kind::language;
  out.id = std::move(modelID);
  out.provider = std::move(providerID);
  out.auth = std::move(auth);
  model::LanguageFields fields;
  fields.api = apiValue;
  out.language = std::move(fields);
  return out;
}

route::Request makeRequest(const model::Model &value, std::string prompt = "hi",
                           bool includeRaw = false) {
  text::RequestInput input;
  input.model = value;
  input.prompt = Json(std::move(prompt));
  input.includeRaw = includeRaw;
  return text::request(input);
}

struct DrainResult {
  Events events;
  std::optional<schema::AIError> error;
};

DrainResult drain(client::EventStream stream) {
  DrainResult result;
  std::vector<schema::StreamEvent> events;
  while (true) {
    auto item = runAwaitable(stream.next());
    if (!item) {
      result.error = std::move(item).error();
      result.events = std::move(events);
      return result;
    }
    if (!item->has_value()) {
      result.events = std::move(events);
      return result;
    }
    events.push_back(std::move(**item));
  }
}

asio::awaitable<schema::TextResponse> generateCustom(const route::Request &request) {
  auto stream = [](const route::Request &value, const client::StreamOptions &options) {
    return client::streamRequestWith(transport::TransportRuntime{}, value, options);
  };
  auto response = co_await client::generateWith(stream, request);
  if (!response) {
    schema::AIError error = std::move(response).error();
    throw std::runtime_error("generate failed: " + error.message());
  }
  co_return std::move(response).value();
}

std::string generatedText(const route::Request &request) {
  auto response = runAwaitable(generateCustom(request));
  return schema::text(schema::Message(response.message));
}

struct FakeHttpState {
  std::vector<executor::HttpRequest> calls;
  std::string body;
  int status = 200;
  std::map<std::string, std::string> headers{{"content-type", "text/plain"}};
  bool classifyStatus = false;
};

asio::awaitable<executor::HandlerResult> respondFromFake(std::shared_ptr<FakeHttpState> state,
                                                        executor::HttpRequest input) {
  state->calls.push_back(input);
  executor::HttpResponse response;
  response.request = std::move(input);
  response.status = state->status;
  response.headers = state->headers;
  response.stream = lazycode::util::fromArray<std::string, schema::AIError>({state->body});
  co_return executor::HandlerResult::ok(std::move(response));
}

executor::Execute fakeExecute(std::shared_ptr<FakeHttpState> state) {
  return [state](const executor::HttpRequest &request, const executor::HttpMiddleware &middleware,
                 const executor::ExecuteOptions &)
             -> asio::awaitable<lazycode::Result<executor::HttpResponse, schema::AIError>> {
    using Outcome = lazycode::Result<executor::HttpResponse, schema::AIError>;
    const executor::HttpHandler base =
        [state](const executor::HttpRequest &input) -> asio::awaitable<executor::HandlerResult> {
      return respondFromFake(state, input);
    };
    executor::HttpHandler handler = base;
    if (middleware) {
      executor::HttpHandler inner = base;
      handler = [middleware, inner](const executor::HttpRequest &input)
          -> asio::awaitable<executor::HandlerResult> { co_return co_await middleware(input, inner); };
    }
    auto response = co_await handler(request);
    if (!response) {
      schema::Network reason;
      reason.message = std::move(response).error();
      co_return Outcome::err(schema::AIError{schema::AIErrorReason{reason}, std::nullopt});
    }
    if (state->classifyStatus) co_return co_await executor::statusError(std::move(response).value());
    co_return Outcome::ok(std::move(response).value());
  };
}

}  // namespace

TEST_CASE("streams the function's events", "[api-make]") {
  const auto echo = api_make::make(
      "echo", [](const route::Request &request, const api_make::Context &) {
        return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(
            std::vector<schema::StreamEvent>{delta("text-0", request.model.id + ":" +
                                                                 std::to_string(request.messages.size())),
                                             finishStop()});
      });
  const auto value = customModel(echo, "local", "echo-1");
  const auto result = drain(client::streamRequestWith(
      transport::TransportRuntime{}, makeRequest(value, "hi", true)));
  REQUIRE(!result.error.has_value());
  REQUIRE(result.events.size() == 2);
  REQUIRE(std::holds_alternative<schema::TextDelta>(result.events[0]));
  const auto &textDelta = std::get<schema::TextDelta>(result.events[0]);
  REQUIRE(textDelta.id == "text-0");
  REQUIRE(textDelta.text == "echo-1:1");
  REQUIRE(std::holds_alternative<schema::Finish>(result.events[1]));
  REQUIRE(std::get<schema::Finish>(result.events[1]).reason == schema::FinishReason::stop);
}

TEST_CASE("sends the function's HttpClient requests through the executor with the caller's middleware",
          "[api-make]") {
  auto state = std::make_shared<FakeHttpState>();
  state->body = "applied {\"model\":\"m\",\"messages\":1}";
  auto calls = std::make_shared<std::atomic<int>>(0);
  struct SendState {
    bool started = false;
    std::vector<schema::StreamEvent> pending;
  };
  const auto fetching = api_make::make(
      "fetching", [calls](const route::Request &request, const api_make::Context &context) {
        auto sendState = std::make_shared<SendState>();
        return client::EventStream([request, context, calls, sendState]() mutable
                                       -> asio::awaitable<client::EventStream::Item> {
          using Item = client::EventStream::Item;
          if (!sendState->started) {
            sendState->started = true;
            ++(*calls);
            executor::HttpRequest httpRequest;
            httpRequest.method = "POST";
            httpRequest.url = "https://echo.example/v1/answer";
            httpRequest.headers["content-type"] = "application/json";
            httpRequest.body = Json{{"model", request.model.id},
                                    {"messages", request.messages.size()}}
                                    .dump();
            auto response = co_await context.send(httpRequest);
            if (!response) co_return Item::err(std::move(response).error());
            auto body = co_await response.value().text();
            if (!body) co_return Item::err(std::move(body).error());
            sendState->pending.push_back(delta("text-0", body.value()));
            sendState->pending.push_back(finishStop());
          }
          if (sendState->pending.empty()) co_return Item::ok(std::nullopt);
          schema::StreamEvent next = std::move(sendState->pending.front());
          sendState->pending.erase(sendState->pending.begin());
          co_return Item::ok(std::move(next));
        });
      });
  auto value = customModel(fetching, "local", "m");
  auto request = makeRequest(value, "hi");
  client::StreamOptions options;
  options.http = executor::HttpMiddleware(
      [](const executor::HttpRequest &input,
         const executor::HttpHandler &handler) -> asio::awaitable<executor::HandlerResult> {
        executor::HttpRequest updated = input;
        updated.headers["x-middleware"] = "applied";
        co_return co_await handler(updated);
      });
  auto result = drain(client::streamRequestWith(
      transport::TransportRuntime{executor::Interface{fakeExecute(state)}}, request, options));
  REQUIRE(!result.error.has_value());
  REQUIRE(state->calls.size() == 1);
  REQUIRE(state->calls[0].url == "https://echo.example/v1/answer");
  REQUIRE(state->calls[0].headers.at("x-middleware") == "applied");
  REQUIRE(state->calls[0].body == std::optional<std::string>(R"({"messages":1,"model":"m"})"));
}

TEST_CASE("fails a failed status with the classified AIError the HttpClientError carries",
          "[api-make]") {
  auto state = std::make_shared<FakeHttpState>();
  state->status = 429;
  state->body = R"({"error":{"message":"Slow down"}})";
  state->headers["retry-after"] = "2";
  state->headers["content-type"] = "application/json";
  state->classifyStatus = true;
  const auto limited = api_make::make(
      "limited", [](const route::Request &, const api_make::Context &context) {
        return client::EventStream([context]() mutable -> asio::awaitable<client::EventStream::Item> {
          using Item = client::EventStream::Item;
          executor::HttpRequest httpRequest;
          httpRequest.method = "GET";
          httpRequest.url = "https://custom.test/v1/answer";
          auto response = co_await context.send(httpRequest);
          if (!response) co_return Item::err(std::move(response).error());
          schema::Finish finish = finishStop();
          co_return Item::ok(schema::StreamEvent(std::move(finish)));
        });
      });
  auto value = customModel(limited, "local", "m");
  auto result = drain(client::streamRequestWith(
      transport::TransportRuntime{executor::Interface{fakeExecute(state)}}, makeRequest(value)));
  REQUIRE(result.error.has_value());
  REQUIRE(std::holds_alternative<schema::RateLimit>(result.error->reason));
  const auto &reason = std::get<schema::RateLimit>(result.error->reason);
  REQUIRE(reason.message == "Slow down");
  REQUIRE(reason.retryAfterMs == std::optional<uint32_t>(2000));
}

TEST_CASE("compiles with the API's name and the whole request as body", "[api-make]") {
  const auto echo = api_make::make(
      "echo", [](const route::Request &, const api_make::Context &) {
        return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(
            std::vector<schema::StreamEvent>{finishStop()});
      });
  provider::Input declared;
  declared.id = "local";
  declared.apis.byKind[api::Kind::language] = {echo};
  auto factory = provider::make(declared);
  REQUIRE(factory.hasValue());
  auto built = factory.value()(provider::Settings{});
  REQUIRE(built.hasValue());
  auto selected = built.value().language("echo-1");
  REQUIRE(selected.hasValue());
  const auto compiled = runAwaitable(client::compileRequest(
      makeRequest(selected.value())));
  REQUIRE(compiled.hasValue());
  REQUIRE(compiled.value().api == "echo");
  REQUIRE(compiled.value().protocol == "echo");
  REQUIRE(compiled.value().model.language->api.host.metadataKey == std::optional<std::string>("local"));
  REQUIRE(compiled.value().body.has_value());
  REQUIRE((*compiled.value().body)["messages"][0]["role"] == Json("user"));
}

TEST_CASE("fails when the function's stream ends without finishing", "[api-make]") {
  const auto unfinished = api_make::make(
      "unfinished", [](const route::Request &, const api_make::Context &) {
        return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(
            std::vector<schema::StreamEvent>{delta("t", "x")});
      });
  const auto value = customModel(unfinished, "local", "m");
  const auto result = drain(client::streamRequestWith(
      transport::TransportRuntime{}, makeRequest(value)));
  REQUIRE(result.error.has_value());
  REQUIRE(std::holds_alternative<schema::Provider>(result.error->reason));
  REQUIRE(std::get<schema::Provider>(result.error->reason).problem ==
          schema::ProviderProblem::incomplete_stream);
}

TEST_CASE("passes provider-level keys, Secret values, and per-request overrides", "[api-make]") {
  const auto capture = api_make::make(
      "capture", [](const route::Request &, const api_make::Context &context) {
        std::vector<schema::StreamEvent> events;
        if (context.apiKey) events.push_back(delta("t", *context.apiKey));
        events.push_back(finishStop());
        return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(std::move(events));
      });
  provider::Input bareInput;
  bareInput.id = "bare";
  bareInput.apis.byKind[api::Kind::language] = {capture};
  auto bare = provider::make(bareInput);
  REQUIRE(bare.hasValue());
  provider::Input keyedInput;
  keyedInput.id = "keyed";
  keyedInput.auth = route::auth::apiKey({"CUSTOM_PRIMARY_KEY", "CUSTOM_FALLBACK_KEY"}, std::nullopt,
                                        std::nullopt, true);
  keyedInput.apis.byKind[api::Kind::language] = {capture};
  auto keyed = provider::make(keyedInput);
  REQUIRE(keyed.hasValue());

  auto bareProvider = bare.value()(provider::Settings{provider::ApiKeySetting{std::string("sk-bare")}});
  REQUIRE(bareProvider.hasValue());
  auto bareModel = bareProvider.value().language("m");
  REQUIRE(bareModel.hasValue());
  REQUIRE(generatedText(makeRequest(bareModel.value())) == "sk-bare");

  auto keyedProvider = keyed.value()(provider::Settings{provider::ApiKeySetting{std::string("sk-keyed")}});
  REQUIRE(keyedProvider.hasValue());
  auto keyedModel = keyedProvider.value().language("m");
  REQUIRE(keyedModel.hasValue());
  REQUIRE(generatedText(makeRequest(keyedModel.value())) == "sk-keyed");

  auto secretProvider = keyed.value()(provider::Settings{provider::ApiKeySetting{
      lazycode::ai::Secret::make("sk-secret")}});
  REQUIRE(secretProvider.hasValue());
  auto secretModel = secretProvider.value().language("m");
  REQUIRE(secretModel.hasValue());
  REQUIRE(generatedText(makeRequest(secretModel.value())) == "sk-secret");

  auto providerKeyed = keyed.value()(provider::Settings{provider::ApiKeySetting{std::string("sk-provider")}});
  REQUIRE(providerKeyed.hasValue());
  auto providerModel = providerKeyed.value().language("m");
  REQUIRE(providerModel.hasValue());
  auto overrideRequest = makeRequest(providerModel.value());
  overrideRequest.apiKey = "sk-request";
  REQUIRE(generatedText(overrideRequest) == "sk-request");

  auto overrideSecretRequest = makeRequest(providerModel.value());
  overrideSecretRequest.apiKey = "sk-request-secret";
  REQUIRE(generatedText(overrideSecretRequest) == "sk-request-secret");
}

TEST_CASE("reads env defaults and passes undefined when unset", "[api-make]") {
  const auto capture = api_make::make(
      "capture", [](const route::Request &, const api_make::Context &context) {
        std::vector<schema::StreamEvent> events;
        if (context.apiKey) events.push_back(delta("t", *context.apiKey));
        events.push_back(finishStop());
        return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(std::move(events));
      });
  provider::Input keyedInput;
  keyedInput.id = "keyed";
  keyedInput.auth = route::auth::apiKey({"CUSTOM_PRIMARY_KEY", "CUSTOM_FALLBACK_KEY"}, std::nullopt,
                                        std::nullopt, true);
  keyedInput.apis.byKind[api::Kind::language] = {capture};
  auto keyed = provider::make(keyedInput);
  REQUIRE(keyed.hasValue());
  auto built = keyed.value()(provider::Settings{});
  REQUIRE(built.hasValue());
  auto keyedModel = built.value().language("m");
  REQUIRE(keyedModel.hasValue());

  const char *previous = std::getenv("CUSTOM_FALLBACK_KEY");
  std::optional<std::string> saved = previous ? std::optional<std::string>(previous) : std::nullopt;
  unsetenv("CUSTOM_PRIMARY_KEY");
  setenv("CUSTOM_FALLBACK_KEY", "sk-env", 1);
  REQUIRE(generatedText(makeRequest(keyedModel.value())) == "sk-env");
  unsetenv("CUSTOM_FALLBACK_KEY");
  REQUIRE(schema::text(schema::Message(runAwaitable(generateCustom(
              makeRequest(keyedModel.value()))).message)).empty());
  if (saved) setenv("CUSTOM_FALLBACK_KEY", saved->c_str(), 1);
}

TEST_CASE("fails with Authentication on an empty or redacted explicit key", "[api-make]") {
  const auto capture = api_make::make(
      "capture", [](const route::Request &, const api_make::Context &context) {
        std::vector<schema::StreamEvent> events;
        if (context.apiKey) events.push_back(delta("t", *context.apiKey));
        events.push_back(finishStop());
        return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(std::move(events));
      });
  const auto bare = api_make::make(
      "bare", [](const route::Request &, const api_make::Context &context) {
        std::vector<schema::StreamEvent> events;
        if (context.apiKey) events.push_back(delta("t", *context.apiKey));
        events.push_back(finishStop());
        return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(std::move(events));
      });
  provider::Input bareInput;
  bareInput.id = "bare";
  bareInput.apis.byKind[api::Kind::language] = {bare};
  auto bareFactory = provider::make(bareInput);
  REQUIRE(bareFactory.hasValue());
  auto bareBuilt = bareFactory.value()(provider::Settings{});
  REQUIRE(bareBuilt.hasValue());
  auto bareModel = bareBuilt.value().language("m");
  REQUIRE(bareModel.hasValue());
  auto emptyModel = bareModel.value();
  emptyModel.auth = lazycode::ai::auth_source::Source{};
  emptyModel.auth.type = lazycode::ai::auth_source::Source::Type::key;
  emptyModel.auth.key = lazycode::ai::Secret::make("");
  auto emptyResult = runAwaitable(client::generateWith(
      [](const route::Request &value, const client::StreamOptions &options) {
        return client::streamRequestWith(transport::TransportRuntime{}, value, options);
      },
      makeRequest(emptyModel)));
  REQUIRE(!emptyResult.hasValue());
  REQUIRE(std::holds_alternative<schema::Authentication>(emptyResult.error().reason));

  provider::Input keyedInput;
  keyedInput.id = "keyed";
  keyedInput.auth = route::auth::apiKey({"CUSTOM_PRIMARY_KEY", "CUSTOM_FALLBACK_KEY"}, std::nullopt,
                                        std::nullopt, true);
  keyedInput.apis.byKind[api::Kind::language] = {capture};
  auto keyedFactory = provider::make(keyedInput);
  REQUIRE(keyedFactory.hasValue());
  auto redactedBuilt = keyedFactory.value()(provider::Settings{
      provider::ApiKeySetting{std::string("<redacted>")}});
  REQUIRE(redactedBuilt.hasValue());
  auto redactedModel = redactedBuilt.value().language("m");
  REQUIRE(redactedModel.hasValue());
  auto redactedResult = runAwaitable(client::generateWith(
      [](const route::Request &value, const client::StreamOptions &options) {
        return client::streamRequestWith(transport::TransportRuntime{}, value, options);
      },
      makeRequest(redactedModel.value())));
  REQUIRE(!redactedResult.hasValue());
  REQUIRE(std::holds_alternative<schema::Authentication>(redactedResult.error().reason));
}

TEST_CASE("leaves keyless and non-key auth undefined", "[api-make]") {
  const auto capture = api_make::make(
      "capture", [](const route::Request &, const api_make::Context &context) {
        std::vector<schema::StreamEvent> events;
        if (context.apiKey) events.push_back(delta("t", *context.apiKey));
        events.push_back(finishStop());
        return lazycode::util::fromArray<schema::StreamEvent, schema::AIError>(std::move(events));
      });
  provider::Input bareInput;
  bareInput.id = "bare";
  bareInput.apis.byKind[api::Kind::language] = {capture};
  auto bare = provider::make(bareInput);
  REQUIRE(bare.hasValue());
  auto bareBuilt = bare.value()(provider::Settings{});
  REQUIRE(bareBuilt.hasValue());
  auto bareModel = bareBuilt.value().language("m");
  REQUIRE(bareModel.hasValue());
  REQUIRE(schema::text(schema::Message(runAwaitable(generateCustom(
              makeRequest(bareModel.value()))).message)).empty());

  provider::Input keyedInput;
  keyedInput.id = "keyed";
  keyedInput.auth = route::auth::apiKey({"CUSTOM_PRIMARY_KEY", "CUSTOM_FALLBACK_KEY"}, std::nullopt,
                                        std::nullopt, true);
  keyedInput.apis.byKind[api::Kind::language] = {capture};
  auto keyed = provider::make(keyedInput);
  REQUIRE(keyed.hasValue());
  provider::Settings falseSettings;
  falseSettings.apiKey = provider::ApiKeySetting(false);
  auto falseBuilt = keyed.value()(falseSettings);
  REQUIRE(falseBuilt.hasValue());
  auto falseModel = falseBuilt.value().language("m");
  REQUIRE(falseModel.hasValue());
  REQUIRE(schema::text(schema::Message(runAwaitable(generateCustom(
              makeRequest(falseModel.value()))).message)).empty());

  provider::Settings tokenSettings;
  tokenSettings.authToken = lazycode::ai::ApiKeyInput(std::string("bearer-token"));
  auto tokenBuilt = keyed.value()(tokenSettings);
  REQUIRE(tokenBuilt.hasValue());
  auto tokenModel = tokenBuilt.value().language("m");
  REQUIRE(tokenModel.hasValue());
  REQUIRE(schema::text(schema::Message(runAwaitable(generateCustom(
              makeRequest(tokenModel.value()))).message)).empty());

  api::LanguageSettings signedPatch;
  signedPatch.auth = route::auth::custom([](const route::auth::AuthInput &input) {
    route::auth::AuthResult headers = input.headers;
    headers.value().set("authorization", "AWS4-HMAC-SHA256 fixture");
    return headers;
  });
  provider::Input signedInput;
  signedInput.id = "sigv4";
  signedInput.apis.byKind[api::Kind::language] = {api::withLanguage(capture, signedPatch)};
  auto signedProvider = provider::make(signedInput);
  REQUIRE(signedProvider.hasValue());
  auto signedBuilt = signedProvider.value()(provider::Settings{
      provider::ApiKeySetting{std::string("sk-ignored")}});
  REQUIRE(signedBuilt.hasValue());
  auto signedModel = signedBuilt.value().language("m");
  REQUIRE(signedModel.hasValue());
  REQUIRE(schema::text(schema::Message(runAwaitable(generateCustom(
              makeRequest(signedModel.value()))).message)).empty());

  api::LanguageSettings oauthPatch;
  oauthPatch.auth = route::auth::custom([](const route::auth::AuthInput &input) {
    route::auth::AuthResult headers = input.headers;
    headers.value().set("authorization", "Bearer tok");
    return headers;
  });
  provider::Input oauthInput;
  oauthInput.id = "oauth";
  oauthInput.apis.byKind[api::Kind::language] = {api::withLanguage(capture, oauthPatch)};
  auto oauthProvider = provider::make(oauthInput);
  REQUIRE(oauthProvider.hasValue());
  auto oauthBuilt = oauthProvider.value()(provider::Settings{
      provider::ApiKeySetting{std::string("sk-ignored")}});
  REQUIRE(oauthBuilt.hasValue());
  auto oauthModel = oauthBuilt.value().language("m");
  REQUIRE(oauthModel.hasValue());
  REQUIRE(schema::text(schema::Message(runAwaitable(generateCustom(
              makeRequest(oauthModel.value()))).message)).empty());
}
