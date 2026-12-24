#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/auth_source.hpp"
#include "ai/embedding.hpp"
#include "ai/embedding_client.hpp"
#include "ai/media.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/protocols/openai_embeddings.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"
#include "util/base64.hpp"
#include "util/stream.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace ec = lazycode::ai::embedding_client;
namespace embedding = lazycode::ai::embedding;
namespace executor = lazycode::ai::route::executor;
namespace media = lazycode::ai::media;
namespace model = lazycode::ai::model;
namespace oai = lazycode::ai::protocols::openai_embeddings;
namespace provider = lazycode::ai::provider;
namespace schema = lazycode::ai::schema;

using Json = lazycode::schema::Json;
using ResponseResult = lazycode::Result<executor::HttpResponse, schema::AIError>;

executor::HttpResponse makeResponse(const executor::HttpRequest &request, int status,
                                    std::map<std::string, std::string> headers, std::string body) {
  executor::HttpResponse response;
  response.request = request;
  response.status = status;
  response.headers = std::move(headers);
  response.stream = lazycode::util::fromArray<std::string, schema::AIError>({std::move(body)});
  return response;
}

executor::Execute unusedExecutor(int *calls = nullptr) {
  return [calls](const executor::HttpRequest &, const executor::HttpMiddleware &,
                 const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    if (calls != nullptr) *calls += 1;
    schema::InvalidRequest reason;
    reason.message = "unexpected network request";
    co_return ResponseResult::err(schema::AIError{reason, std::nullopt});
  };
}

model::Model openAiModel(const std::string &id = "text-embedding-3-small") {
  provider::Input input;
  input.id = "openai";
  input.baseURL = std::string(oai::DEFAULT_BASE_URL);
  input.auth = lazycode::ai::route::auth::apiKey({"OPENAI_API_KEY"});
  input.apis.byKind[api::Kind::embedding] = std::vector<api::AnyApi>{oai::api()};
  auto factory = provider::make(std::move(input));
  REQUIRE(factory);
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("openai-key")};
  auto built = factory.value()(settings);
  REQUIRE(built);
  auto created = built.value().build(api::Kind::embedding, id, std::nullopt);
  REQUIRE(created);
  return created.value();
}

model::Model nvidiaModel(const std::string &id = "nvidia/nemotron-3.5-embed-1b") {
  provider::Input input;
  input.id = "openai-compatible";
  input.idFromSettings = true;
  input.requireBaseURL = true;
  input.auth = lazycode::ai::route::auth::apiKey({});
  input.apis.byKind[api::Kind::embedding] = std::vector<api::AnyApi>{oai::api()};
  auto factory = provider::make(std::move(input));
  REQUIRE(factory);
  provider::Settings settings;
  settings.provider = "nvidia";
  settings.baseURL = "https://integrate.api.nvidia.test/v1/";
  settings.apiKey = provider::ApiKeySetting{std::string("nvidia-key")};
  settings.body = Json{{"truncate", "END"}};
  auto built = factory.value()(settings);
  REQUIRE(built);
  auto created = built.value().build(api::Kind::embedding, id, std::nullopt);
  REQUIRE(created);
  return created.value();
}

embedding::RequestInput embeddingInput(const model::Model &value, std::vector<embedding::ValueInput> values) {
  embedding::RequestInput input;
  input.model = value;
  input.values = std::move(values);
  return input;
}

model::Model boundModel(const api::EmbeddingApi &value, const std::string &providerID, const std::string &id,
                        std::optional<schema::ModelOptions> options = std::nullopt) {
  model::Model out;
  out.kind = api::Kind::embedding;
  out.id = id;
  out.provider = providerID;
  out.auth = lazycode::ai::auth_source::sourceOf(value.auth);
  model::Deployment deployment;
  deployment.api = value;
  deployment.options = std::move(options);
  out.deployment = std::move(deployment);
  return out;
}

executor::Execute recordingExecutor(std::vector<executor::HttpRequest> &calls) {
  return [&calls](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                  const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    calls.push_back(request);
    auto response = makeResponse(request, 400, {{"content-type", "application/json"}}, "{}");
    co_return co_await executor::statusError(std::move(response));
  };
}

api::EmbeddingSettings fixtureSettings() {
  api::EmbeddingSettings patch;
  patch.baseURL = "https://media.test/v1";
  patch.auth = lazycode::ai::route::auth::Authentication(lazycode::ai::route::auth::bearer("fixture"));
  return patch;
}

}  // namespace

TEST_CASE("sends text values to OpenAI and returns vectors in value order", "[embedding]") {
  const model::Model value = openAiModel();
  std::optional<executor::HttpRequest> seen;
  std::string seenText;
  executor::Execute execute =
      [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    seen = request;
    seenText = request.body.value_or("");
    const Json body = Json::parse(seenText);
    REQUIRE(request.url == "https://api.openai.com/v1/embeddings");
    REQUIRE(request.headers.at("authorization") == "Bearer openai-key");
    REQUIRE(body == Json::parse(R"({
      "encoding_format": "float",
      "user": "user-1",
      "model": "text-embedding-3-small",
      "input": ["first", "second"],
      "dimensions": 2
    })"));
    const Json response = Json::parse(R"({
      "object": "list",
      "model": "text-embedding-3-small",
      "data": [
        {"object": "embedding", "index": 1, "embedding": [0.3, 0.4]},
        {"object": "embedding", "index": 0, "embedding": [0.1, 0.2]}
      ],
      "usage": {"prompt_tokens": 4, "total_tokens": 4}
    })");
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, response.dump()));
  };

  auto input = embeddingInput(value, {std::string("first"), std::string("second")});
  input.dimensions = 2;
  input.inputType = std::string("query");
  input.native = schema::NativeOptions{{"user", "user-1"}};
  const auto client = ec::make(execute);
  auto response = runAwaitable(ec::generate(client, input));
  REQUIRE(response);
  REQUIRE(seen.has_value());
  REQUIRE(response.value().embeddings == std::vector<std::vector<double>>{{0.1, 0.2}, {0.3, 0.4}});
  REQUIRE(response.value().usage ==
          std::optional<schema::Usage>(schema::Usage{.inputTokens = 4, .totalTokens = 4}));
  REQUIRE(response.value().native ==
          std::optional<schema::NativeMetadata>(Json::parse(R"({
            "openai": {
              "model": "text-embedding-3-small",
              "usage": {"prompt_tokens": 4, "total_tokens": 4}
            }
          })")));
}

TEST_CASE("sends host fields through a custom OpenAI-compatible endpoint and decodes base64 vectors",
          "[embedding]") {
  const model::Model value = nvidiaModel();
  const float first = 1.0f;
  const float second = -2.0f;
  std::vector<uint8_t> bytes(8);
  std::memcpy(bytes.data(), &first, 4);
  std::memcpy(bytes.data() + 4, &second, 4);
  const std::string vector = lazycode::util::bytesToBase64(bytes);

  executor::Execute execute =
      [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    const Json body = Json::parse(request.body.value_or(""));
    REQUIRE(request.url == "https://integrate.api.nvidia.test/v1/embeddings");
    REQUIRE(request.headers.at("authorization") == "Bearer nvidia-key");
    REQUIRE(body == Json::parse(R"({
      "encoding_format": "base64",
      "input_type": "passage",
      "truncate": "END",
      "model": "nvidia/nemotron-3.5-embed-1b",
      "input": ["a document"]
    })"));
    const Json response = Json{{"data", Json::array({Json{{"embedding", vector}}})}};
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, response.dump()));
  };

  auto input = embeddingInput(value, {std::string("a document")});
  input.native = Json{{"input_type", "passage"}, {"encoding_format", "base64"}};
  const auto client = ec::make(execute);
  auto response = runAwaitable(ec::generate(client, input));
  REQUIRE(response);
  REQUIRE(response.value().embeddings == std::vector<std::vector<double>>{{1.0, -2.0}});
  REQUIRE_FALSE(response.value().usage.has_value());
  REQUIRE(response.value().native == std::optional<schema::NativeMetadata>(Json{{"nvidia", Json::object()}}));
}

TEST_CASE("fails with InvalidOutput when a base64 embedding byte length is not a multiple of 4",
          "[embedding]") {
  const model::Model value = openAiModel();
  executor::Execute execute =
      [](const executor::HttpRequest &request, const executor::HttpMiddleware &,
         const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    const Json body = Json{{"data", Json::array({Json{{"index", 0}, {"embedding", "AAAA"}}})}};
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, body.dump()));
  };
  auto input = embeddingInput(value, {std::string("hi")});
  input.native = Json{{"encoding_format", "base64"}};
  const auto client = ec::make(execute);
  auto failed = runAwaitable(ec::generate(client, input));
  REQUIRE_FALSE(failed);
  REQUIRE(schema::tag(failed.error().reason) == "InvalidOutput");
  REQUIRE(failed.error().message().find("multiple of 4") != std::string::npos);
}

TEST_CASE("rejects media values before sending them to OpenAI", "[embedding]") {
  int calls = 0;
  const auto client = ec::make(unusedExecutor(&calls));
  const model::Model value = openAiModel();
  auto input = embeddingInput(
      value, {std::string("caption"), media::bytes({1, 2, 3}, "image/png")});
  auto failed = runAwaitable(ec::generate(client, input));
  REQUIRE_FALSE(failed);
  REQUIRE(schema::tag(failed.error().reason) == "Unsupported");
  REQUIRE(failed.error().message().find("embeds text only") != std::string::npos);
  REQUIRE(calls == 0);
}

TEST_CASE("rejects an empty value list", "[embedding]") {
  int calls = 0;
  const auto client = ec::make(unusedExecutor(&calls));
  const model::Model value = openAiModel();
  auto input = embeddingInput(value, {});
  auto failed = runAwaitable(ec::generate(client, input));
  REQUIRE_FALSE(failed);
  REQUIRE(schema::tag(failed.error().reason) == "InvalidRequest");
  REQUIRE(failed.error().message().find("Embedding values must not be empty") != std::string::npos);
  REQUIRE(calls == 0);
}

TEST_CASE("fails when the host returns a different number of vectors", "[embedding]") {
  const model::Model value = openAiModel();
  executor::Execute execute =
      [](const executor::HttpRequest &request, const executor::HttpMiddleware &,
         const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    const Json body = Json{{"data", Json::array({Json{{"index", 0}, {"embedding", Json::array({0.1})}}})}};
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, body.dump()));
  };
  const auto client = ec::make(execute);
  auto input = embeddingInput(value, {std::string("one"), std::string("two")});
  auto failed = runAwaitable(ec::generate(client, input));
  REQUIRE_FALSE(failed);
  REQUIRE(schema::tag(failed.error().reason) == "InvalidOutput");
  REQUIRE(failed.error().message().find("Expected 2 embeddings, got 1") != std::string::npos);
}

// ---------------------------------------------------------------------------
// api-media.test.ts (embedding cases)
// ---------------------------------------------------------------------------

TEST_CASE("splits embedding requests by the API's maxValues", "[embedding]") {
  auto patch = fixtureSettings();
  patch.maxValues = api::ByModel<std::size_t>(std::size_t(2));
  const auto apiValue = api::withEmbedding(oai::api(), patch);
  const auto value = boundModel(apiValue, "openai", "test-model");

  std::vector<executor::HttpRequest> calls;
  const auto client = ec::make(recordingExecutor(calls));
  auto input = embeddingInput(value, {std::string("one"), std::string("two"), std::string("three")});
  auto outcome = runAwaitable(ec::generate(client, input));
  REQUIRE_FALSE(outcome);
  REQUIRE(calls.size() == 2);
  REQUIRE(Json::parse(calls[0].body.value_or(""))["input"] == Json::array({"one", "two"}));
  REQUIRE(Json::parse(calls[1].body.value_or(""))["input"] == Json::array({"three"}));
}

TEST_CASE("picks maxValues by model ID", "[embedding]") {
  auto patch = fixtureSettings();
  patch.maxValues = api::ByModel<std::size_t>(std::function<std::optional<std::size_t>(const std::string &)>(
      [](const std::string &id) -> std::optional<std::size_t> {
        if (id == "one-at-a-time") return 1;
        return std::nullopt;
      }));
  const auto apiValue = api::withEmbedding(oai::api(), patch);

  std::vector<executor::HttpRequest> firstCalls;
  {
    const auto value = boundModel(apiValue, "openai", "one-at-a-time");
    const auto client = ec::make(recordingExecutor(firstCalls));
    auto input = embeddingInput(value, {std::string("one"), std::string("two"), std::string("three")});
    auto outcome = runAwaitable(ec::generate(client, input));
    REQUIRE_FALSE(outcome);
  }
  REQUIRE(firstCalls.size() == 3);

  std::vector<executor::HttpRequest> secondCalls;
  {
    const auto value = boundModel(apiValue, "openai", "batched");
    const auto client = ec::make(recordingExecutor(secondCalls));
    auto input = embeddingInput(value, {std::string("one"), std::string("two"), std::string("three")});
    auto outcome = runAwaitable(ec::generate(client, input));
    REQUIRE_FALSE(outcome);
  }
  REQUIRE(secondCalls.size() == 1);
}

TEST_CASE("sends the API's query and headers on decision and embedding APIs", "[embedding]") {
  api::EmbeddingApi base = oai::api();
  base.headers = api::StringRecord{{"x-version", "1"}, {"x-pin", "api"}};
  auto patch = fixtureSettings();
  patch.query = api::StringRecord{{"v", "2"}};
  patch.headers = api::StringRecord{{"x-pin", "host"}};
  const auto apiValue = api::withEmbedding(base, patch);

  schema::ModelOptions options;
  schema::HttpOptions http;
  http.headers = std::map<std::string, std::string>{{"x-model", "1"}};
  options.http = http;
  const auto value = boundModel(apiValue, "proxy", "test-model", options);

  std::vector<executor::HttpRequest> calls;
  const auto client = ec::make(recordingExecutor(calls));
  auto input = embeddingInput(value, {std::string("one"), std::string("two"), std::string("three")});
  auto outcome = runAwaitable(ec::generate(client, input));
  REQUIRE_FALSE(outcome);
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].url == "https://media.test/v1/embeddings?v=2");
  REQUIRE(calls[0].headers.at("x-version") == "1");
  REQUIRE(calls[0].headers.at("x-pin") == "host");
  REQUIRE(calls[0].headers.at("x-model") == "1");
}

TEST_CASE("merges embedding query params and ignores explicit undefined fields across chained with calls",
          "[embedding]") {
  auto first = fixtureSettings();
  first.query = api::StringRecord{{"api-version", "2025-01-01"}};
  auto apiValue = api::withEmbedding(oai::api(), first);
  api::EmbeddingSettings second;
  second.query = api::StringRecord{{"trace", "1"}};
  apiValue = api::withEmbedding(apiValue, second);
  api::EmbeddingSettings third;
  third.headers = api::StringRecord{{"x-extra", "1"}};
  apiValue = api::withEmbedding(apiValue, third);
  const auto value = boundModel(apiValue, "openai", "test-model");

  std::vector<executor::HttpRequest> calls;
  const auto client = ec::make(recordingExecutor(calls));
  auto input = embeddingInput(value, {std::string("one"), std::string("two"), std::string("three")});
  auto outcome = runAwaitable(ec::generate(client, input));
  REQUIRE_FALSE(outcome);
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].url == "https://media.test/v1/embeddings?api-version=2025-01-01&trace=1");
  REQUIRE(calls[0].headers.at("x-extra") == "1");
}

TEST_CASE("reads an effect base URL for embeddings when the request is sent", "[embedding]") {
  auto patch = fixtureSettings();
  auto apiValue = api::withEmbedding(oai::api(), patch);
  apiValue.host.baseURL = api::BaseURL(std::function<std::optional<std::string>(const std::string &)>(
      [](const std::string &) -> std::optional<std::string> { return "https://media.test/v1"; }));
  const auto value = boundModel(apiValue, "openai", "test-model");

  std::vector<executor::HttpRequest> calls;
  const auto client = ec::make(recordingExecutor(calls));
  auto input = embeddingInput(value, {std::string("one"), std::string("two"), std::string("three")});
  auto outcome = runAwaitable(ec::generate(client, input));
  REQUIRE_FALSE(outcome);
  REQUIRE(calls.size() == 1);
  REQUIRE(calls[0].url == "https://media.test/v1/embeddings");
}
