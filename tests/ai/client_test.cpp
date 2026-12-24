#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/media.hpp"
#include "ai/model.hpp"
#include "ai/route/client.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/framing.hpp"
#include "ai/route/request.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "support/awaitable.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace endpoint = lazycode::ai::route::endpoint;
namespace media = lazycode::ai::media;
namespace model = lazycode::ai::model;
namespace route = lazycode::ai::route;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;

// A protocol whose body is a snapshot of the prepared request, so the
// pipeline is tested without a provider protocol.
route::LanguageProtocol snapshotProtocol() {
  route::LanguageProtocol protocol;
  protocol.id = "snapshot";
  protocol.nativeKeys = {"store"};
  protocol.body.from = [](const route::Request &request) -> asio::awaitable<lazycode::Result<Json, schema::AIError>> {
    Json body = Json::object();
    const auto put = [&](const char *key, const auto &value) {
      if (value) body[key] = *value;
    };
    put("maxTokens", request.maxTokens);
    put("temperature", request.temperature);
    put("topP", request.topP);
    put("topK", request.topK);
    put("frequencyPenalty", request.frequencyPenalty);
    put("presencePenalty", request.presencePenalty);
    put("seed", request.seed);
    body["stop"] = request.stop ? Json(*request.stop) : Json();
    body["native"] = request.native ? *request.native : Json();
    body["tools"] = lazycode::schema::encode(request.tools);
    body["system"] = lazycode::schema::encode(request.system);
    Json messages = Json::array();
    for (const auto &message : request.messages) messages.push_back(lazycode::schema::encode(message));
    body["messages"] = std::move(messages);
    body["httpHeaders"] = request.http && request.http->headers ? Json(*request.http->headers) : Json();
    co_return lazycode::Result<Json, schema::AIError>::ok(std::move(body));
  };
  return protocol;
}

api::LanguageApi chatApi(route::LanguageProtocol protocol = snapshotProtocol()) {
  route::HttpInput input;
  input.name = "chat-completions";
  input.protocol = std::move(protocol);
  input.path = endpoint::path<route::WireJson, route::Request>(std::string("/v1/chat"));
  input.framing = route::framing::sse;
  auto built = route::http(std::move(input));
  built.host.baseURL = api::BaseURL(std::string("https://api.test/v1"));
  return built;
}

model::Model languageModel(api::LanguageApi value = chatApi()) {
  model::Model out;
  out.kind = api::Kind::language;
  out.id = "gpt-4o-mini";
  out.provider = "openai";
  out.language = model::LanguageFields{.api = std::move(value)};
  return out;
}

text::RequestInput input(const model::Model &value) {
  text::RequestInput out;
  out.model = value;
  out.prompt = Json("Say hello.");
  return out;
}

Json compileBody(const route::Request &request) {
  const auto compiled = runAwaitable(client::compileRequest(request));
  REQUIRE(compiled);
  REQUIRE(compiled.value().body.has_value());
  return *compiled.value().body;
}

}  // namespace

TEST_CASE("compiles bodies with route defaults, model defaults, and call options in order", "[client]") {
  api::LanguageApi api = chatApi();
  schema::RequestOptions route_options;
  route_options.maxTokens = 10;
  route_options.temperature = 1;
  route_options.stop = std::vector<std::string>{"route"};
  route_options.native = schema::NativeOptions{{"store", false}, {"reasoningEffort", "low"}};
  api.options = route_options;

  model::Model value = languageModel(api);
  schema::RequestOptions model_options;
  model_options.maxTokens = 20;
  model_options.temperature = 0.5;
  model_options.frequencyPenalty = 0.25;
  model_options.stop = std::vector<std::string>{"model"};
  model_options.native = schema::NativeOptions{{"reasoningEffort", "medium"}};
  value.language->options = model_options;

  auto request_input = input(value);
  request_input.maxTokens = 30;
  request_input.topP = 0.9;
  request_input.stop = std::vector<std::string>{"request"};
  request_input.native = schema::NativeOptions{{"store", true}};

  const Json body = compileBody(text::request(request_input));
  REQUIRE(body["maxTokens"] == Json(30));
  REQUIRE(body["temperature"] == Json(0.5));
  REQUIRE(body["topP"] == Json(0.9));
  REQUIRE(body["frequencyPenalty"] == Json(0.25));
  REQUIRE(body["stop"] == Json::parse(R"(["request"])"));
  REQUIRE(body["native"] == Json::parse(R"({"reasoningEffort": "medium", "store": true})"));
}

TEST_CASE("drops sampling options the model marks unsupported", "[client]") {
  model::Model value = languageModel();
  value.language->capabilities =
      schema::Capabilities{.temperature = false, .topP = false};
  schema::RequestOptions model_options;
  model_options.temperature = 0.5;
  value.language->options = model_options;

  auto request_input = input(value);
  request_input.topP = 0.9;
  request_input.maxTokens = 30;

  const Json body = compileBody(text::request(request_input));
  REQUIRE(!body.contains("temperature"));
  REQUIRE(!body.contains("topP"));
  REQUIRE(body["maxTokens"] == Json(30));
}

TEST_CASE("compiles an API path, query and headers", "[client]") {
  api::LanguageApi api = chatApi();
  api.query = api::StringRecord{{"trace", "1"}};
  api.wire->path = endpoint::EndpointPart<route::WireJson, route::Request>(
      std::function<std::string(const endpoint::EndpointInput<route::WireJson, route::Request> &)>(
          [](const endpoint::EndpointInput<route::WireJson, route::Request> &input) {
            return "/v1/" + input.request.model.id;
          }));
  api.wire->headers = [](const route::Request &) {
    return std::map<std::string, std::string>{{"x-api", "2"}, {"x-shared", "api"}};
  };

  auto request_input = input(languageModel(api));
  schema::RequestHttpOptions http;
  http.headers = std::map<std::string, std::string>{{"x-shared", "request"}};
  request_input.http = http;

  const auto request = text::request(request_input);
  const auto compiled = runAwaitable(client::compile(request));
  REQUIRE(compiled);
  REQUIRE(compiled.value().prepared.has_value());
  const auto &prepared = *compiled.value().prepared;
  REQUIRE(prepared.request.url.find("/v1/gpt-4o-mini") != std::string::npos);
  REQUIRE(prepared.request.url.find("trace=1") != std::string::npos);
  REQUIRE(prepared.request.headers.at("x-api") == "2");
  REQUIRE(prepared.request.headers.at("x-shared") == "request");
}

TEST_CASE("rejects local file references", "[client]") {
  schema::MediaPart part{media::url("file:///tmp/a.png")};
  auto request_input = input(languageModel());
  request_input.prompt.reset();
  request_input.messages = {text::MessageInput(schema::makeUser(Json::array({lazycode::schema::encode(part)})))};
  const auto request = text::request(request_input);
  const auto compiled = runAwaitable(client::compileRequest(request));
  REQUIRE(!compiled);
  REQUIRE(compiled.error().message().find("Local file references must be read with ai.file(path)") !=
          std::string::npos);
}

TEST_CASE("rejects a forced tool choice that names no tool", "[client]") {
  auto request_input = input(languageModel());
  request_input.toolChoice = schema::ToolChoice{.type = "tool", .name = std::string("ghost")};
  const auto request = text::request(request_input);
  const auto compiled = runAwaitable(client::compileRequest(request));
  REQUIRE(!compiled);
  REQUIRE(compiled.error().message().find("Tool choice names \"ghost\"") != std::string::npos);
}

TEST_CASE("requires a base URL", "[client]") {
  api::LanguageApi api = chatApi();
  api.host.baseURL = std::nullopt;
  const auto compiled = runAwaitable(client::compileRequest(text::request(input(languageModel(api)))));
  REQUIRE(!compiled);
  REQUIRE(compiled.error().message().find("openai/chat-completions needs a baseURL") != std::string::npos);
}

TEST_CASE("projects tool schemas and places cache markers before the body", "[client]") {
  model::Model value = languageModel();
  value.id = "kimi-k3";
  schema::Capabilities::Cache cache;
  cache.explicit_ = std::variant<bool, schema::Capabilities::CacheExplicit>(true);
  value.language->capabilities = schema::Capabilities{
      .cache = std::variant<bool, schema::Capabilities::Cache>(cache)};

  auto request_input = input(value);
  request_input.system = Json::parse(R"([{"type": "text", "text": "Sys"}])");
  schema::ToolDefinition lookup;
  lookup.name = "lookup";
  lookup.description = "Lookup";
  lookup.inputSchema = Json::parse(R"({"properties": {"mode": {"enum": ["fast"]}}})");
  request_input.tools.push_back(text::ToolInput(schema::ToolEntry(lookup)));

  const Json body = compileBody(text::request(request_input));
  REQUIRE(body["tools"][0]["inputSchema"]["type"] == Json("object"));
  REQUIRE(body["tools"][0]["inputSchema"]["properties"]["mode"]["type"] == Json("string"));
  REQUIRE(body["tools"][0]["cache"] == Json::parse(R"({"type": "ephemeral"})"));
  REQUIRE(body["system"][0]["cache"] == Json::parse(R"({"type": "ephemeral"})"));
  REQUIRE(body["messages"][0]["content"][0]["cache"] == Json::parse(R"({"type": "ephemeral"})"));
}

TEST_CASE("compileRequest exposes a custom API's request as its body", "[client]") {
  api::LanguageApi api;
  api.name = "custom";
  api.kind = api::Kind::language;
  const auto compiled = runAwaitable(client::compileRequest(text::request(input(languageModel(api)))));
  REQUIRE(compiled);
  REQUIRE(compiled.value().api == "custom");
  REQUIRE(compiled.value().protocol == "custom");
  REQUIRE(compiled.value().transport == "custom");
  REQUIRE(compiled.value().body.has_value());
  REQUIRE((*compiled.value().body)["messages"][0]["role"] == Json("user"));
}
