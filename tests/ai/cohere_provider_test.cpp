#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/providers/cohere.hpp"
#include "ai/route/client.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "ai/text.hpp"
#include "ai/text_runtime.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace cohere = lazycode::ai::providers::cohere;
namespace executor = lazycode::ai::route::executor;
namespace provider = lazycode::ai::provider;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;
namespace runtime = lazycode::ai::text_runtime;

using Json = lazycode::schema::Json;

provider::Settings fixtureSettings() {
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("fixture")};
  return settings;
}

executor::Execute fixedSse(std::string body) {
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

executor::Execute fixedError(int status, std::string body) {
  return [status, body = std::move(body)](const executor::HttpRequest &request,
                                          const executor::HttpMiddleware &,
                                          const executor::ExecuteOptions &)
             -> asio::awaitable<lazycode::Result<executor::HttpResponse, schema::AIError>> {
    executor::HttpResponse response;
    response.request = request;
    response.status = status;
    response.headers["content-type"] = "application/json";
    response.stream = lazycode::util::fromArray<std::string, schema::AIError>({body});
    co_return co_await executor::statusError(std::move(response));
  };
}

text::RequestInput requestFor(const lazycode::ai::model::Model &model) {
  text::RequestInput input;
  input.model = model;
  input.prompt = Json("Hi");
  return input;
}

}  // namespace

TEST_CASE("Cohere exposes native and compatible endpoints without Core remapping", "[cohere-provider]") {
  auto built = cohere::cohere(fixtureSettings());
  REQUIRE(built);
  const provider::Provider &value = built.value();

  auto nativeModel = value.language("command-a-03-2025");
  REQUIRE(nativeModel);
  REQUIRE(api::baseURL(nativeModel.value().language->api.host.baseURL, nativeModel.value().id) ==
          std::optional<std::string>("https://api.cohere.com/v2"));

  provider::Definition compatibility;
  compatibility.api = "chat-completions";
  auto compatibleModel = value.language("command-a-03-2025", compatibility);
  REQUIRE(compatibleModel);
  REQUIRE(api::baseURL(compatibleModel.value().language->api.host.baseURL, compatibleModel.value().id) ==
          std::optional<std::string>("https://api.cohere.ai/compatibility/v1"));

  provider::Settings settings = fixtureSettings();
  settings.headers = std::map<std::string, std::string>{{"X-Test", "yes"}};
  settings.body = Json{{"temperature", 0}};
  auto withOptions = cohere::model("command-a-03-2025", settings);
  REQUIRE(withOptions);
  REQUIRE(withOptions.value().language->options.has_value());
  REQUIRE(withOptions.value().language->options->http.has_value());
  REQUIRE(withOptions.value().language->options->http->body ==
          std::optional<Json>(Json{{"temperature", 0}}));
}

TEST_CASE("Cohere compatibility omits unsupported OpenAI fields", "[cohere-provider]") {
  auto model = cohere::chatModel("command-a-reasoning-08-2025", fixtureSettings());
  REQUIRE(model);

  text::RequestInput input;
  input.model = model.value();
  input.prompt = Json("Hello");
  input.native = Json{{"reasoningEffort", "high"}};
  input.maxTokens = 64;

  auto compiled = runAwaitable(client::compileRequest(text::request(input)));
  REQUIRE(compiled);
  REQUIRE(compiled.value().body.has_value());
  const Json &body = *compiled.value().body;
  REQUIRE(body["reasoning_effort"] == Json("high"));
  REQUIRE(body["max_tokens"] == Json(64));
  REQUIRE(body["stream"] == Json(true));
  REQUIRE(body["stream_options"] == Json{{"include_usage", true}});
  for (const char *key : {"store", "max_completion_tokens", "parallel_tool_calls", "prompt_cache_key"})
    REQUIRE_FALSE(body.contains(key));
}

TEST_CASE("Cohere rejects incomplete streams", "[cohere-provider]") {
  auto model = cohere::model("command-a-03-2025", fixtureSettings());
  REQUIRE(model);
  const std::string body = "data: {\"type\":\"message-start\"}\n\ndata: [DONE]\n\n";
  const auto service = client::textOperations(executor::Interface{fixedSse(body)});
  auto failed = runAwaitable(runtime::generate(service, requestFor(model.value())));
  REQUIRE_FALSE(failed);
  const schema::AIError &error = failed.error();
  REQUIRE(std::holds_alternative<schema::Provider>(error.reason));
  const auto &reason = std::get<schema::Provider>(error.reason);
  REQUIRE(reason.problem == schema::ProviderProblem::incomplete_stream);
  REQUIRE(error.message().find("The provider response ended unexpectedly.") != std::string::npos);
  REQUIRE(error.isRetryable());
}

TEST_CASE("Cohere HTTP errors map to AI error reasons", "[cohere-provider]") {
  struct ErrorCase {
    int status;
    std::optional<std::string> errorType;
    std::string message;
    std::string tag;
    bool retry;
  };
  const std::vector<ErrorCase> errors = {
      {401, std::nullopt, "Incorrect API key provided: ***-123.", "Authentication", false},
      {404, std::nullopt, "model 'no-such-model-xyz' not found", "InvalidRequest", false},
      {400, std::nullopt, "invalid request: temperature must be between 0 and 2.0 inclusive.", "InvalidRequest",
       false},
      {400, std::string("TOO_MANY_TOKENS"),
       "too many tokens: size limit exceeded by 168512 tokens. The limit for this model is 132000 tokens.",
       "ContextOverflow", false},
      {400, std::string("TOO_MANY_TOKENS"),
       "too many tokens: max tokens must be less than or equal to 4096, the maximum output length for this model - "
       "received 1000000.",
       "InvalidRequest", false},
      {402, std::nullopt, "Please add or update your payment method to continue", "QuotaExceeded", false},
      {429, std::nullopt, "You are using a Trial key, which is limited to 40 API calls / minute.", "RateLimit", true},
      {500, std::nullopt, "internal server error", "Provider", true},
  };

  auto model = cohere::model("command-a-03-2025", fixtureSettings());
  REQUIRE(model);
  for (const auto &item : errors) {
    Json body = Json::object();
    body["id"] = "fixture";
    body["message"] = item.message;
    if (item.errorType) body["error_type"] = *item.errorType;
    const auto service = client::textOperations(
        executor::Interface{fixedError(item.status, body.dump())});
    auto failed = runAwaitable(runtime::generate(service, requestFor(model.value())));
    REQUIRE_FALSE(failed);
    const schema::AIError &error = failed.error();
    REQUIRE(schema::tag(error.reason) == item.tag);
    REQUIRE(error.message() == item.message);
    REQUIRE(error.isRetryable() == item.retry);
  }
}
