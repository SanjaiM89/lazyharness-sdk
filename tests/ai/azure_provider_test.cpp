#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/providers/azure.hpp"
#include "ai/route/client.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace azure = lazycode::ai::providers::azure;
namespace client = lazycode::ai::route::client;
namespace provider = lazycode::ai::provider;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;
using lazycode::ai::ApiKeyInput;

provider::Settings azureSettings() {
  provider::Settings settings;
  const provider::ApiKeySetting key = ApiKeyInput("key");
  settings.apiKey = key;
  Json extra = Json::object();
  extra["resourceName"] = "fixture";
  settings.extra = std::move(extra);
  return settings;
}

lazycode::ai::model::Model messagesModel() {
  auto built = azure::azure(azureSettings());
  REQUIRE(built);
  provider::Definition definition;
  definition.api = "messages";
  auto selected = built.value().language("claude-haiku-4-5", definition);
  REQUIRE(selected);
  return selected.value();
}

schema::ToolDefinition toolDefinition(const std::string &name) {
  schema::ToolDefinition out;
  out.name = name;
  out.description = name;
  out.inputSchema = Json::parse(R"({"type": "object", "properties": {}})");
  return out;
}

text::RequestInput requestFor(const lazycode::ai::model::Model &model) {
  text::RequestInput input;
  input.model = model;
  input.prompt = Json("Hi");
  return input;
}

lazycode::Result<client::Compiled, schema::AIError> compile(const text::RequestInput &input) {
  return runAwaitable(client::compile(text::request(input)));
}

std::string headerValue(const std::map<std::string, std::string> &headers, const std::string &name) {
  const auto found = headers.find(name);
  return found == headers.end() ? std::string() : found->second;
}

bool hasHeader(const std::map<std::string, std::string> &headers, const std::string &name) {
  return headers.find(name) != headers.end();
}

const std::string &preparedUrl(const client::Compiled &compiled) {
  REQUIRE(compiled.prepared.has_value());
  return compiled.prepared->request.url;
}

}  // namespace

TEST_CASE("applies the cache policy to the last tool, system and message", "[azure-provider]") {
  auto model = messagesModel();
  for (const auto &cache : {std::optional<Json>(), std::optional<Json>(Json{{"ttl", "1h"}})}) {
    text::RequestInput input = requestFor(model);
    input.tools = {text::ToolInput(schema::ToolEntry(toolDefinition("first"))),
                   text::ToolInput(schema::ToolEntry(toolDefinition("last")))};
    input.system = Json("Sys");
    if (cache) {
      schema::CachePolicyObject policy;
      policy.ttl = "1h";
      input.cache = schema::CachePolicy(policy);
    }
    auto compiled = compile(input);
    REQUIRE(compiled);
    REQUIRE(compiled.value().body.has_value());
    const Json &body = *compiled.value().body;
    Json marker{{"type", "ephemeral"}};
    if (cache) marker["ttl"] = "1h";
    REQUIRE(body["tools"][0]["name"] == Json("first"));
    REQUIRE(body["tools"][1]["name"] == Json("last"));
    REQUIRE(body["tools"][1]["cache_control"] == marker);
    REQUIRE_FALSE(body["tools"][0].contains("cache_control"));
    REQUIRE(body["system"].is_array());
    REQUIRE(body["system"][0]["cache_control"] == marker);
    REQUIRE(body["messages"][0]["content"][0]["cache_control"] == marker);
  }
  text::RequestInput input = requestFor(model);
  input.tools = {text::ToolInput(schema::ToolEntry(toolDefinition("first"))),
                 text::ToolInput(schema::ToolEntry(toolDefinition("last")))};
  input.system = Json("Sys");
  input.cache = schema::CachePolicy(std::string("none"));
  auto disabled = compile(input);
  REQUIRE(disabled);
  REQUIRE(disabled.value().body.has_value());
  REQUIRE_FALSE(disabled.value().body->dump().find("cache_control") != std::string::npos);
}

TEST_CASE("sends Anthropic Messages to the Foundry resource with x-api-key", "[azure-provider]") {
  auto compiled = compile(requestFor(messagesModel()));
  REQUIRE(compiled);
  REQUIRE(preparedUrl(compiled.value()) ==
          "https://fixture.services.ai.azure.com/anthropic/v1/messages");
  const auto &headers = compiled.value().prepared->request.headers;
  REQUIRE(headerValue(headers, "x-api-key") == "key");
  REQUIRE_FALSE(hasHeader(headers, "api-key"));
  REQUIRE(headerValue(headers, "anthropic-version") == "2023-06-01");
}

TEST_CASE("uses a configured baseURL as is", "[azure-provider]") {
  provider::Settings settings;
  const provider::ApiKeySetting key = ApiKeyInput("key");
  settings.apiKey = key;
  settings.baseURL = "https://gateway.example/anthropic/v1/";
  auto built = azure::azure(settings);
  REQUIRE(built);
  provider::Definition definition;
  definition.api = "messages";
  auto model = built.value().language("claude", definition);
  REQUIRE(model);
  auto compiled = compile(requestFor(model.value()));
  REQUIRE(compiled);
  REQUIRE(preparedUrl(compiled.value()) == "https://gateway.example/anthropic/v1/messages");
}

TEST_CASE("sends per-request apiKey in api-key or x-api-key instead of Authorization", "[azure-provider]") {
  provider::Settings settings = azureSettings();
  settings.headers = std::map<std::string, std::string>{{"authorization", "Bearer stale"}};
  auto built = azure::azure(settings);
  REQUIRE(built);
  const provider::Provider &value = built.value();

  auto defaultModel = value.language("gpt-5");
  REQUIRE(defaultModel);
  auto chatModel = value.language("gpt-5", provider::Definition{.api = "chat-completions"});
  REQUIRE(chatModel);
  auto messages = value.language("claude-haiku-4-5", provider::Definition{.api = "messages"});
  REQUIRE(messages);

  auto request = [](const lazycode::ai::model::Model &model) {
    text::RequestInput input = requestFor(model);
    input.apiKey = "k2";
    return compile(input);
  };

  auto responses = request(defaultModel.value());
  REQUIRE(responses);
  REQUIRE(headerValue(responses.value().prepared->request.headers, "api-key") == "k2");
  REQUIRE_FALSE(hasHeader(responses.value().prepared->request.headers, "authorization"));

  auto chat = request(chatModel.value());
  REQUIRE(chat);
  REQUIRE(headerValue(chat.value().prepared->request.headers, "api-key") == "k2");
  REQUIRE_FALSE(hasHeader(chat.value().prepared->request.headers, "authorization"));

  auto anthropic = request(messages.value());
  REQUIRE(anthropic);
  REQUIRE(headerValue(anthropic.value().prepared->request.headers, "x-api-key") == "k2");
  REQUIRE_FALSE(hasHeader(anthropic.value().prepared->request.headers, "authorization"));
}
