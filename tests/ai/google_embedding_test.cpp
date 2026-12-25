#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ai/api.hpp"
#include "ai/auth_source.hpp"
#include "ai/embedding.hpp"
#include "ai/embedding_client.hpp"
#include "ai/media.hpp"
#include "ai/model.hpp"
#include "ai/protocols/google_embed_content.hpp"
#include "ai/protocols/google_vertex_embed_content.hpp"
#include "ai/protocols/google_vertex_predict_embeddings.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace ec = lazycode::ai::embedding_client;
namespace embedding = lazycode::ai::embedding;
namespace executor = lazycode::ai::route::executor;
namespace media = lazycode::ai::media;
namespace model = lazycode::ai::model;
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

model::Model boundModel(const api::EmbeddingApi &value, const std::string &providerID, const std::string &id) {
  model::Model out;
  out.kind = api::Kind::embedding;
  out.id = id;
  out.provider = providerID;
  out.auth = lazycode::ai::auth_source::sourceOf(value.auth);
  model::Deployment deployment;
  deployment.api = value;
  out.deployment = std::move(deployment);
  return out;
}

embedding::RequestInput embeddingInput(const model::Model &value, std::vector<embedding::ValueInput> values) {
  embedding::RequestInput input;
  input.model = value;
  input.values = std::move(values);
  return input;
}

api::EmbeddingSettings fixtureSettings() {
  api::EmbeddingSettings patch;
  patch.baseURL = "https://embedding.test/v1beta";
  patch.auth = lazycode::ai::route::auth::Authentication(lazycode::ai::route::auth::bearer("fixture"));
  return patch;
}

}  // namespace

TEST_CASE("google embedContent batches values as one content each and maps inputType to taskType",
          "[google-embedding]") {
  const model::Model value =
      boundModel(api::withEmbedding(lazycode::ai::protocols::google_embed_content::api(), fixtureSettings()),
                 "google", "gemini-embedding-2");
  std::optional<executor::HttpRequest> seen;
  executor::Execute execute =
      [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    seen = request;
    REQUIRE(request.url ==
            "https://embedding.test/v1beta/models/gemini-embedding-2:batchEmbedContents");
    REQUIRE(request.headers.at("authorization") == "Bearer fixture");
    const Json fields = Json::parse(R"({
      "taskType": "RETRIEVAL_DOCUMENT",
      "outputDimensionality": 256,
      "title": "Restroom"
    })");
    Json expected = Json::parse(R"({
      "requests": [
        {"model": "models/gemini-embedding-2", "content": {"parts": [{"text": "a caption"}]}},
        {"model": "models/gemini-embedding-2",
         "content": {"parts": [{"inlineData": {"mimeType": "image/png", "data": "iVBORw0KGgo="}}]}}
      ]
    })");
    for (auto &entry : expected["requests"]) {
      for (const auto &[key, field] : fields.items()) entry[key] = field;
    }
    REQUIRE(Json::parse(request.body.value_or("")) == expected);
    const Json response = Json::parse(R"({
      "embeddings": [{"values": [0.1, 0.2]}, {"values": [0.3, 0.4]}],
      "usageMetadata": {"promptTokenCount": 260}
    })");
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, response.dump()));
  };

  auto input = embeddingInput(value, {std::string("a caption"), media::base64("iVBORw0KGgo=", "image/png")});
  input.dimensions = 256;
  input.inputType = std::string("document");
  input.native = schema::NativeOptions{{"title", "Restroom"}};
  auto response = runAwaitable(ec::generate(ec::make(execute), input));
  REQUIRE(response);
  REQUIRE(seen.has_value());
  REQUIRE(response.value().embeddings == std::vector<std::vector<double>>{{0.1, 0.2}, {0.3, 0.4}});
  REQUIRE(response.value().usage == std::optional<schema::Usage>(schema::Usage{.inputTokens = 260}));
  REQUIRE(response.value().native == std::optional<schema::NativeMetadata>(
                                           Json{{"google", Json{{"usageMetadata", Json{{"promptTokenCount", 260}}}}}}));
}

TEST_CASE("google embedContent lets a taskType option override inputType and merges host body",
          "[google-embedding]") {
  const model::Model value =
      boundModel(api::withEmbedding(lazycode::ai::protocols::google_embed_content::api(), fixtureSettings()),
                 "google", "gemini-embedding-001");
  executor::Execute execute =
      [](const executor::HttpRequest &request, const executor::HttpMiddleware &,
         const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    const Json expected = Json::parse(R"({
      "requests": [
        {
          "model": "models/gemini-embedding-001",
          "content": {"parts": [{"text": "query"}]},
          "taskType": "CODE_RETRIEVAL_QUERY"
        }
      ],
      "extra": true
    })");
    REQUIRE(Json::parse(request.body.value_or("")) == expected);
    const Json response = Json{{"embeddings", Json::array({Json{{"values", Json::array({1})}}})}};
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, response.dump()));
  };

  auto input = embeddingInput(value, {std::string("query")});
  input.inputType = std::string("query");
  input.native = schema::NativeOptions{{"taskType", "CODE_RETRIEVAL_QUERY"}};
  input.http = schema::RequestHttpOptions{};
  input.http->body = Json{{"extra", true}};
  auto response = runAwaitable(ec::generate(ec::make(execute), input));
  REQUIRE(response);
  REQUIRE_FALSE(response.value().usage.has_value());
  REQUIRE(response.value().native == std::optional<schema::NativeMetadata>(Json{{"google", Json::object()}}));
}

TEST_CASE("google embedContent splits more than 100 values across batches and joins them in order",
          "[google-embedding]") {
  const model::Model value =
      boundModel(api::withEmbedding(lazycode::ai::protocols::google_embed_content::api(), fixtureSettings()),
                 "google", "gemini-embedding-2");
  std::vector<std::size_t> sizes;
  executor::Execute execute =
      [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    const Json body = Json::parse(request.body.value_or(""));
    const auto &requests = body.at("requests");
    sizes.push_back(requests.size());
    Json embeddings = Json::array();
    for (const auto &entry : requests) {
      const std::string text = entry.at("content").at("parts").at(0).at("text").get<std::string>();
      embeddings.push_back(Json{{"values", Json::array({std::stod(text)})}});
    }
    const Json response = Json{{"embeddings", embeddings},
                               {"usageMetadata", Json{{"promptTokenCount", requests.size()}}}};
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, response.dump()));
  };

  std::vector<embedding::ValueInput> values;
  for (int index = 0; index < 105; ++index) values.push_back(std::to_string(index));
  auto response = runAwaitable(ec::generate(ec::make(execute), embeddingInput(value, std::move(values))));
  REQUIRE(response);
  std::sort(sizes.begin(), sizes.end());
  REQUIRE(sizes == std::vector<std::size_t>{5, 100});
  std::vector<std::vector<double>> expected;
  for (int index = 0; index < 105; ++index) expected.push_back({static_cast<double>(index)});
  REQUIRE(response.value().embeddings == expected);
  REQUIRE(response.value().usage == std::optional<schema::Usage>(schema::Usage{.inputTokens = 105}));
  REQUIRE(response.value().native ==
          std::optional<schema::NativeMetadata>(Json{{"google", Json{{"responses",
              Json::array({Json{{"usageMetadata", Json{{"promptTokenCount", 100}}}},
                           Json{{"usageMetadata", Json{{"promptTokenCount", 5}}}}})}}}}));
}

TEST_CASE("google embedContent fails InvalidOutput on malformed responses and preserves body", "[google-embedding]") {
  const model::Model value =
      boundModel(api::withEmbedding(lazycode::ai::protocols::google_embed_content::api(), fixtureSettings()),
                 "google", "gemini-embedding-2");
  const std::string raw = R"({"embeddings": [{"values": []}], "usageMetadata": null})";
  executor::Execute execute =
      [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, raw));
  };
  auto response =
      runAwaitable(ec::generate(ec::make(execute), embeddingInput(value, {std::string("x")})));
  REQUIRE_FALSE(response);
  REQUIRE(schema::tag(response.error().reason) == "InvalidOutput");
  REQUIRE(response.error().message() == "Google embedContent returned an invalid response");
  const auto &reason = std::get<schema::InvalidOutput>(response.error().reason);
  REQUIRE(reason.route == "google-embed-content");
  REQUIRE(reason.body == raw);
}

TEST_CASE("vertex embedContent sends one request per value with embedContentConfig", "[google-embedding]") {
  const model::Model value =
      boundModel(api::withEmbedding(lazycode::ai::protocols::google_vertex_embed_content::api(), fixtureSettings()),
                 "vertex", "gemini-embedding-2");
  std::vector<Json> bodies;
  std::vector<std::string> urls;
  executor::Execute execute =
      [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    urls.push_back(request.url);
    const Json body = Json::parse(request.body.value_or(""));
    bodies.push_back(body);
    const bool isText = body.at("content").at("parts").at(0).contains("text");
    const Json response = Json{
        {"embedding", Json{{"values", Json::array({isText ? 1 : 2})}}},
        {"usageMetadata", Json{{"promptTokenCount", 3}}},
        {"truncated", false},
    };
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, response.dump()));
  };

  auto input = embeddingInput(value, {std::string("first"), media::base64("JVBERi0=", "application/pdf")});
  input.dimensions = 128;
  input.native = schema::NativeOptions{{"documentOcr", true}};
  auto response = runAwaitable(ec::generate(ec::make(execute), input));
  REQUIRE(response);
  REQUIRE(urls.size() == 2);
  for (const auto &url : urls)
    REQUIRE(url == "https://embedding.test/v1beta/models/gemini-embedding-2:embedContent");
  Json config = Json{{"outputDimensionality", 128}, {"documentOcr", true}};
  REQUIRE(bodies[0] == Json{{"content", Json{{"parts", Json::array({Json{{"text", "first"}}})}}},
                            {"embedContentConfig", config}});
  REQUIRE(bodies[1] ==
          Json{{"content", Json{{"parts", Json::array(
                                    {Json{{"inlineData", Json{{"mimeType", "application/pdf"}, {"data", "JVBERi0="}}}}})}}},
               {"embedContentConfig", config}});
  REQUIRE(response.value().embeddings == std::vector<std::vector<double>>{{1}, {2}});
  REQUIRE(response.value().usage == std::optional<schema::Usage>(schema::Usage{.inputTokens = 6}));
  REQUIRE(response.value().native ==
          std::optional<schema::NativeMetadata>(Json{{"vertex", Json{{"responses", Json::array({
              Json{{"usageMetadata", Json{{"promptTokenCount", 3}}}, {"truncated", false}},
              Json{{"usageMetadata", Json{{"promptTokenCount", 3}}}, {"truncated", false}},
          })}}}}));
}

TEST_CASE("vertex embedContent omits embedContentConfig without options and merges host body",
          "[google-embedding]") {
  const model::Model value =
      boundModel(api::withEmbedding(lazycode::ai::protocols::google_vertex_embed_content::api(), fixtureSettings()),
                 "vertex", "gemini-embedding-2");
  executor::Execute execute =
      [](const executor::HttpRequest &request, const executor::HttpMiddleware &,
         const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    REQUIRE(Json::parse(request.body.value_or("")) ==
            Json{{"content", Json{{"parts", Json::array({Json{{"text", "only"}}})}}}, {"extra", true}});
    const Json response = Json{{"embedding", Json{{"values", Json::array({4})}}}};
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, response.dump()));
  };
  auto input = embeddingInput(value, {std::string("only")});
  input.http = schema::RequestHttpOptions{};
  input.http->body = Json{{"extra", true}};
  auto response = runAwaitable(ec::generate(ec::make(execute), input));
  REQUIRE(response);
  REQUIRE_FALSE(response.value().usage.has_value());
  REQUIRE(response.value().native == std::optional<schema::NativeMetadata>(Json{{"vertex", Json::object()}}));
}

TEST_CASE("vertex embedContent rejects malformed truncated and embedding fields", "[google-embedding]") {
  const model::Model value =
      boundModel(api::withEmbedding(lazycode::ai::protocols::google_vertex_embed_content::api(), fixtureSettings()),
                 "vertex", "gemini-embedding-2");
  const std::string raw = R"({"embedding": {"values": [1]}, "truncated": "no"})";
  executor::Execute execute =
      [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, raw));
  };
  auto response = runAwaitable(ec::generate(ec::make(execute), embeddingInput(value, {std::string("x")})));
  REQUIRE_FALSE(response);
  REQUIRE(schema::tag(response.error().reason) == "InvalidOutput");
  REQUIRE(response.error().message() == "Google Vertex embedContent returned an invalid response");
  REQUIRE(std::get<schema::InvalidOutput>(response.error().reason).body == raw);
}

TEST_CASE("vertex predict embeds text instances with task/title options and merges host body",
          "[google-embedding]") {
  const model::Model value = boundModel(
      api::withEmbedding(lazycode::ai::protocols::google_vertex_predict_embeddings::api(), fixtureSettings()),
      "vertex", "text-embedding-005");
  executor::Execute execute =
      [](const executor::HttpRequest &request, const executor::HttpMiddleware &,
         const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    REQUIRE(request.url == "https://embedding.test/v1beta/models/text-embedding-005:predict");
    const Json body = Json::parse(request.body.value_or(""));
    const Json expected = Json::parse(R"({
      "instances": [
        {"content": "first", "task_type": "RETRIEVAL_DOCUMENT", "title": "Doc"},
        {"content": "second", "task_type": "RETRIEVAL_DOCUMENT", "title": "Doc"}
      ],
      "parameters": {"outputDimensionality": 128, "autoTruncate": false},
      "extra": true
    })");
    REQUIRE(body == expected);
    const Json response = Json::parse(R"({
      "predictions": [
        {"embeddings": {"values": [0.1, 0.2],
          "statistics": {"token_count": 4, "truncated": false, "custom": "kept"}}},
        {"embeddings": {"values": [0.3], "statistics": {"token_count": 6}}}
      ],
      "metadata": {"billableCharacterCount": 11, "nested": {"a": 1}}
    })");
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, response.dump()));
  };

  auto input = embeddingInput(value, {std::string("first"), std::string("second")});
  input.dimensions = 128;
  input.inputType = std::string("document");
  input.native = schema::NativeOptions{{"title", "Doc"}, {"autoTruncate", true}};
  input.http = schema::RequestHttpOptions{};
  input.http->body = Json{{"parameters", Json{{"autoTruncate", false}}}, {"extra", true}};
  auto response = runAwaitable(ec::generate(ec::make(execute), input));
  REQUIRE(response);
  REQUIRE(response.value().embeddings == std::vector<std::vector<double>>{{0.1, 0.2}, {0.3}});
  REQUIRE(response.value().usage == std::optional<schema::Usage>(schema::Usage{.inputTokens = 10}));
  const Json expectedNative = Json::parse(R"({
    "vertex": {
      "statistics": [
        {"token_count": 4, "truncated": false, "custom": "kept"},
        {"token_count": 6}
      ],
      "metadata": {"billableCharacterCount": 11, "nested": {"a": 1}}
    }
  })");
  REQUIRE(response.value().native == std::optional<schema::NativeMetadata>(expectedNative));
}

TEST_CASE("vertex predict rejects media values as Unsupported", "[google-embedding]") {
  const model::Model value = boundModel(
      api::withEmbedding(lazycode::ai::protocols::google_vertex_predict_embeddings::api(), fixtureSettings()),
      "vertex", "text-embedding-005");
  executor::Execute execute =
      [](const executor::HttpRequest &, const executor::HttpMiddleware &,
         const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    FAIL("media values must fail before sending");
    co_return ResponseResult::ok(executor::HttpResponse{});
  };
  auto response = runAwaitable(ec::generate(
      ec::make(execute), embeddingInput(value, {std::string("ok"), media::base64("AQID", "image/png")})));
  REQUIRE_FALSE(response);
  REQUIRE(schema::tag(response.error().reason) == "Unsupported");
  const auto &reason = std::get<schema::Unsupported>(response.error().reason);
  REQUIRE(reason.operation == "embedding.media");
  REQUIRE(reason.provider == "vertex");
  REQUIRE(reason.route == "google-vertex-predict-embeddings");
  REQUIRE(reason.message ==
          "text-embedding-005 on Vertex :predict embeds text only; use gemini-embedding-2 for media values");
}

TEST_CASE("vertex predict uses endpoint paths, taskType override, and omits missing usage", "[google-embedding]") {
  const model::Model value = boundModel(
      api::withEmbedding(lazycode::ai::protocols::google_vertex_predict_embeddings::api(), fixtureSettings()),
      "vertex", "endpoints/12345");
  executor::Execute execute =
      [](const executor::HttpRequest &request, const executor::HttpMiddleware &,
         const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    REQUIRE(request.url == "https://embedding.test/v1beta/endpoints/12345:predict");
    const Json expected = Json::parse(R"({
      "instances": [
        {"content": "query", "task_type": "CODE_RETRIEVAL_QUERY", "title": "Title"}
      ]
    })");
    REQUIRE(Json::parse(request.body.value_or("")) == expected);
    const Json response = Json::parse(R"({
      "predictions": [{"embeddings": {"values": [7]}}]
    })");
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, response.dump()));
  };

  auto input = embeddingInput(value, {std::string("query")});
  input.inputType = std::string("query");
  input.native = schema::NativeOptions{{"taskType", "CODE_RETRIEVAL_QUERY"}, {"title", "Title"}};
  auto response = runAwaitable(ec::generate(ec::make(execute), input));
  REQUIRE(response);
  REQUIRE(response.value().embeddings == std::vector<std::vector<double>>{{7}});
  REQUIRE_FALSE(response.value().usage.has_value());
  REQUIRE(response.value().native ==
          std::optional<schema::NativeMetadata>(Json{{"vertex", Json{{"statistics", Json::array({Json::object()})}}}}));
}

TEST_CASE("vertex predict fails InvalidOutput on malformed responses and preserves body", "[google-embedding]") {
  const model::Model value = boundModel(
      api::withEmbedding(lazycode::ai::protocols::google_vertex_predict_embeddings::api(), fixtureSettings()),
      "vertex", "text-embedding-005");
  const std::string raw = R"({"predictions": [{"embeddings": {"values": [1, "bad"]}}]})";
  executor::Execute execute =
      [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, raw));
  };
  auto response = runAwaitable(ec::generate(ec::make(execute), embeddingInput(value, {std::string("x")})));
  REQUIRE_FALSE(response);
  REQUIRE(schema::tag(response.error().reason) == "InvalidOutput");
  REQUIRE(response.error().message() == "Google Vertex text embeddings returned an invalid response");
  const auto &reason = std::get<schema::InvalidOutput>(response.error().reason);
  REQUIRE(reason.route == "google-vertex-predict-embeddings");
  REQUIRE(reason.body == raw);
}

TEST_CASE("vertex predict splits more than 250 values and joins native responses", "[google-embedding]") {
  const model::Model value = boundModel(
      api::withEmbedding(lazycode::ai::protocols::google_vertex_predict_embeddings::api(), fixtureSettings()),
      "vertex", "text-embedding-005");
  std::vector<std::size_t> sizes;
  executor::Execute execute =
      [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
          const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    const Json body = Json::parse(request.body.value_or(""));
    const auto &instances = body.at("instances");
    sizes.push_back(instances.size());
    Json predictions = Json::array();
    for (const auto &entry : instances) {
      REQUIRE(entry.at("task_type") == "RETRIEVAL_QUERY");
      predictions.push_back(Json{
          {"embeddings", Json{{"values", Json::array({std::stod(entry.at("content").get<std::string>())})},
                              {"statistics", Json{{"token_count", 1}}}}}});
    }
    const Json response = Json{{"predictions", predictions}};
    co_return ResponseResult::ok(
        makeResponse(request, 200, {{"content-type", "application/json"}}, response.dump()));
  };

  std::vector<embedding::ValueInput> values;
  for (int index = 0; index < 251; ++index) values.push_back(std::to_string(index));
  auto input = embeddingInput(value, std::move(values));
  input.inputType = std::string("query");
  auto response = runAwaitable(ec::generate(ec::make(execute), input));
  REQUIRE(response);
  std::sort(sizes.begin(), sizes.end());
  REQUIRE(sizes == std::vector<std::size_t>{1, 250});
  REQUIRE(response.value().embeddings.size() == 251);
  REQUIRE(response.value().usage == std::optional<schema::Usage>(schema::Usage{.inputTokens = 251}));
  REQUIRE(response.value().native.has_value());
  const auto &responses = response.value().native->at("vertex").at("responses");
  REQUIRE(responses.size() == 2);
  REQUIRE(responses[0].at("statistics").size() + responses[1].at("statistics").size() == 251);
}
