#include <catch2/catch_test_macros.hpp>

#include <zlib.h>
#include <zstd.h>

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <asio.hpp>

#include "ai/api.hpp"
#include "ai/embedding.hpp"
#include "ai/embedding_client.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/providers/openai.hpp"
#include "ai/route/client.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/options.hpp"
#include "ai/text.hpp"
#include "ai/text_runtime.hpp"
#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace ec = lazycode::ai::embedding_client;
namespace embedding = lazycode::ai::embedding;
namespace executor = lazycode::ai::route::executor;
namespace model = lazycode::ai::model;
namespace provider = lazycode::ai::provider;
namespace runtime = lazycode::ai::text_runtime;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;
using ResponseResult = lazycode::Result<executor::HttpResponse, schema::AIError>;

struct Seen {
  std::optional<std::string> encoding;
  std::string body;
};

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

std::optional<std::string> header(const std::map<std::string, std::string> &headers, const std::string &name) {
  for (const auto &[key, value] : headers)
    if (lower(key) == name) return value;
  return std::nullopt;
}

std::string gunzip(const std::string &body) {
  z_stream stream{};
  REQUIRE(inflateInit2(&stream, 15 + 16) == Z_OK);
  struct End {
    z_stream *stream;
    ~End() { inflateEnd(stream); }
  } end{&stream};

  stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(body.data()));
  stream.avail_in = static_cast<uInt>(body.size());
  std::string out;
  char buffer[4096];
  int status = Z_OK;
  do {
    stream.next_out = reinterpret_cast<Bytef *>(buffer);
    stream.avail_out = sizeof(buffer);
    status = inflate(&stream, Z_NO_FLUSH);
    REQUIRE((status == Z_OK || status == Z_STREAM_END));
    out.append(buffer, sizeof(buffer) - stream.avail_out);
  } while (status != Z_STREAM_END);
  return out;
}

std::string zstdDecompress(const std::string &body) {
  const unsigned long long size = ZSTD_getFrameContentSize(body.data(), body.size());
  REQUIRE(size != ZSTD_CONTENTSIZE_ERROR);
  REQUIRE(size != ZSTD_CONTENTSIZE_UNKNOWN);
  std::string out(static_cast<std::size_t>(size), '\0');
  const std::size_t result = ZSTD_decompress(out.data(), out.size(), body.data(), body.size());
  REQUIRE(!ZSTD_isError(result));
  out.resize(result);
  return out;
}

std::string sseEvents(std::initializer_list<Json> chunks) {
  std::string out;
  for (const auto &chunk : chunks) out += "data: " + chunk.dump() + "\n\n";
  out += "data: [DONE]\n\n";
  return out;
}

Json deltaChunk(const Json &delta, std::optional<std::string> finishReason = std::nullopt) {
  Json choice{{"delta", delta}, {"finish_reason", finishReason ? Json(*finishReason) : Json(nullptr)}};
  return Json{{"id", "chatcmpl_fixture"}, {"choices", Json::array({choice})}, {"usage", nullptr}};
}

provider::Settings testSettings() {
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("test")};
  settings.baseURL = std::string("https://api.openai.test/v1/");
  return settings;
}

model::Model chatModel() {
  auto built = lazycode::ai::providers::openai::openai(testSettings());
  INFO((built ? std::string("built") : built.error().message()));
  REQUIRE(built);
  provider::Definition definition;
  definition.api = std::string("chat-completions");
  auto selected = built.value().language("gpt-4.1-mini", definition);
  INFO((selected ? std::string("selected") : selected.error().message()));
  REQUIRE(selected);
  return selected.value();
}

model::Model embeddingModel() {
  auto built = lazycode::ai::providers::openai::openai(testSettings());
  INFO((built ? std::string("built") : built.error().message()));
  REQUIRE(built);
  auto selected = built.value().build(api::Kind::embedding, "text-embedding-3-small", std::nullopt);
  INFO((selected ? std::string("selected") : selected.error().message()));
  REQUIRE(selected);
  return selected.value();
}

asio::awaitable<ResponseResult> serve(Seen &seen, const executor::HttpRequest &request, std::string body,
                                      std::string contentType) {
  seen.encoding = header(request.headers, "content-encoding");
  seen.body = request.body.value_or("");
  executor::HttpResponse response;
  response.request = request;
  response.status = 200;
  if (!contentType.empty()) response.headers["content-type"] = std::move(contentType);
  response.stream = lazycode::util::fromArray<std::string, schema::AIError>({std::move(body)});
  co_return co_await executor::statusError(std::move(response));
}

asio::awaitable<lazycode::Result<schema::TextResponse, schema::AIError>> sendChat(
    const model::Model &value, const std::string &prompt, std::optional<schema::RequestEncoding> encoding,
    Seen &seen) {
  const std::string body = sseEvents({deltaChunk(Json{{"role", "assistant"}, {"content", "Hi"}}),
                                      deltaChunk(Json::object(), std::string("stop"))});
  executor::Execute execute =
      [&seen, body](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                    const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    co_return co_await serve(seen, request, body, "text/event-stream");
  };
  auto service = client::textOperations(executor::Interface{std::move(execute)});
  text::RequestInput input;
  input.model = value;
  input.prompt = Json(prompt);
  if (encoding) {
    schema::RequestHttpOptions http;
    http.encoding = encoding;
    input.http = http;
  }
  co_return co_await runtime::generate(service, text::request(input));
}

asio::awaitable<lazycode::Result<embedding::Response, schema::AIError>> sendEmbedding(
    const model::Model &value, std::optional<schema::RequestEncoding> encoding, Seen &seen) {
  const std::string body = R"({"data":[{"embedding":[0.1],"index":0}]})";
  executor::Execute execute =
      [&seen, body](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                    const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    co_return co_await serve(seen, request, body, "application/json");
  };
  auto interface = ec::make(std::move(execute));
  embedding::RequestInput input;
  input.model = value;
  input.values = {std::string("hi")};
  if (encoding) {
    schema::RequestHttpOptions http;
    http.encoding = encoding;
    input.http = http;
  }
  co_return co_await ec::generate(interface, input);
}

std::string decodeBody(const std::string &body, const std::string &encoding) {
  if (encoding == "gzip") return gunzip(body);
  return zstdDecompress(body);
}

}  // namespace

TEST_CASE("compresses the JSON body with the requested encoding", "[request-encoding]") {
  const model::Model value = chatModel();
  for (const auto &[encoding, name] :
       std::vector<std::pair<schema::RequestEncoding, std::string>>{{schema::RequestEncoding::zstd, "zstd"},
                                                                    {schema::RequestEncoding::gzip, "gzip"}}) {
    Seen seen;
    const auto result = runAwaitable(sendChat(value, "Hello", encoding, seen));
    REQUIRE(result);
    REQUIRE(seen.encoding == std::optional<std::string>(name));
    const Json body = Json::parse(decodeBody(seen.body, name));
    REQUIRE(body.at("model") == std::string("gpt-4.1-mini"));
  }
}

TEST_CASE("sends plain JSON when unset or none", "[request-encoding]") {
  const model::Model value = chatModel();
  for (const auto &encoding : std::vector<std::optional<schema::RequestEncoding>>{std::nullopt,
                                                                                 schema::RequestEncoding::none}) {
    Seen seen;
    const auto result = runAwaitable(sendChat(value, "Hello", encoding, seen));
    REQUIRE(result);
    REQUIRE(!seen.encoding.has_value());
    const Json body = Json::parse(seen.body);
    REQUIRE(body.at("model") == std::string("gpt-4.1-mini"));
  }
}

TEST_CASE("compresses JSON bodies on media, decision, and embedding routes", "[request-encoding]") {
  const model::Model value = embeddingModel();

  const auto send = [&](std::optional<schema::RequestEncoding> encoding) {
    Seen seen;
    const auto result = runAwaitable(sendEmbedding(value, encoding, seen));
    REQUIRE(result);
    return seen;
  };

  const Seen gzip = send(schema::RequestEncoding::gzip);
  REQUIRE(gzip.encoding == std::optional<std::string>("gzip"));
  REQUIRE(Json::parse(gunzip(gzip.body)).at("model") == std::string("text-embedding-3-small"));

  const Seen zstd = send(schema::RequestEncoding::zstd);
  REQUIRE(zstd.encoding == std::optional<std::string>("zstd"));
  REQUIRE(Json::parse(zstdDecompress(zstd.body)).at("model") == std::string("text-embedding-3-small"));

  const Seen plain = send(schema::RequestEncoding::none);
  REQUIRE(!plain.encoding.has_value());
  REQUIRE(Json::parse(plain.body).at("model") == std::string("text-embedding-3-small"));
}
