#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/client.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/framing.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "ai/text.hpp"
#include "support/awaitable.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace client = lazycode::ai::route::client;
namespace endpoint = lazycode::ai::route::endpoint;
namespace model = lazycode::ai::model;
namespace provider = lazycode::ai::provider;
namespace protocol = lazycode::ai::protocols::openai_chat;
namespace route = lazycode::ai::route;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using Json = lazycode::schema::Json;

api::LanguageSettings hostSettings() {
  api::LanguageSettings patch;
  patch.baseURL = "https://api.deepseek.com/v1";
  patch.auth = route::auth::bearer("fixture");
  patch.metadataKey = "deepseek";
  return patch;
}

model::Model languageModel(const api::LanguageApi &value, const std::string &id = "deepseek-chat",
                           const std::string &providerID = "deepseek") {
  provider::Input input;
  input.id = providerID;
  input.apis.byKind[api::Kind::language] = std::vector<api::AnyApi>{value};
  auto factory = provider::make(std::move(input));
  REQUIRE(factory.hasValue());
  auto built = factory.value()(provider::Settings{});
  REQUIRE(built.hasValue());
  auto created = built.value().language(id);
  REQUIRE(created.hasValue());
  return created.value();
}

route::Request requestFor(const model::Model &value, const std::string &prompt = "hi") {
  text::RequestInput input;
  input.model = value;
  input.prompt = Json(prompt);
  return text::request(input);
}

client::Compiled compileOk(const route::Request &request) {
  auto compiled = runAwaitable(client::compile(request));
  REQUIRE(compiled.hasValue());
  return compiled.value();
}

}  // namespace

TEST_CASE("returns a copy that sends to the host it names", "[api-with]") {
  const api::LanguageApi base = protocol::api();
  REQUIRE(!base.host.baseURL.has_value());
  const api::LanguageApi bound = api::withLanguage(base, hostSettings());
  REQUIRE(bound.wire == base.wire);
  REQUIRE(base.host.baseURL.has_value() == false);

  const auto compiled = compileOk(requestFor(languageModel(bound)));
  REQUIRE(compiled.prepared.has_value());
  REQUIRE(compiled.prepared->request.url == "https://api.deepseek.com/v1/chat/completions");
  REQUIRE(compiled.prepared->request.headers.at("authorization") == "Bearer fixture");
}

TEST_CASE("merges capabilities, compatibility and options over the API's", "[api-with]") {
  api::LanguageApi value = protocol::api();
  schema::Capabilities startCaps;
  startCaps.store = false;
  schema::Capabilities::Tools startTools;
  startTools.strict = true;
  startCaps.tools = startTools;
  value.capabilities = startCaps;

  api::LanguageSettings first;
  schema::Capabilities firstCaps;
  schema::Capabilities::Tools firstTools;
  firstTools.choice = std::vector<std::string>{"auto"};
  firstCaps.tools = firstTools;
  first.capabilities = firstCaps;
  schema::LanguageModelCompatibility firstCompatibility;
  firstCompatibility.maxTokensField =
      lazycode::schema::model_compatibility::MaxTokensField::max_tokens;
  first.compatibility = firstCompatibility;
  auto apiValue = api::withLanguage(value, first);

  api::LanguageSettings second;
  schema::LanguageModelCompatibility secondCompatibility;
  secondCompatibility.reasoningField = "reasoning";
  second.compatibility = secondCompatibility;
  schema::RequestOptions secondOptions;
  secondOptions.native = schema::NativeOptions{{"a", 1}};
  second.options = secondOptions;
  apiValue = api::withLanguage(apiValue, second);

  api::LanguageSettings third;
  api::ByModel<schema::RequestOptions> optionsByModel;
  optionsByModel.byID = [](const std::string &modelID) -> std::optional<schema::RequestOptions> {
    schema::RequestOptions options;
    options.native = schema::NativeOptions{{"b", modelID}};
    return options;
  };
  third.options = optionsByModel;
  apiValue = api::withLanguage(apiValue, third);

  const auto capabilities = api::byModel(*apiValue.capabilities, "m");
  REQUIRE(capabilities->store == std::optional<bool>(false));
  REQUIRE(capabilities->tools->strict == std::optional<bool>(true));
  REQUIRE(capabilities->tools->choice == std::optional<std::vector<std::string>>({"auto"}));
  const auto compatibility = api::byModel(*apiValue.compatibility, "m");
  REQUIRE(compatibility->maxTokensField == std::optional<lazycode::schema::model_compatibility::MaxTokensField>(
                                             lazycode::schema::model_compatibility::MaxTokensField::max_tokens));
  REQUIRE(compatibility->reasoningField == std::optional<std::string>("reasoning"));

  const auto built = languageModel(apiValue, "m", "p");
  REQUIRE(built.language->options.has_value());
  REQUIRE(built.language->options->native ==
          std::optional<schema::NativeOptions>(schema::NativeOptions{{"a", 1}, {"b", "m"}}));
}

TEST_CASE("sends the API's query and headers", "[api-with]") {
  api::LanguageApi custom = protocol::api();
  custom.wire = std::make_shared<api::LanguageWire>(*custom.wire);
  custom.wire->headers = [](const route::Request &) {
    return std::map<std::string, std::string>{{"x-version", "1"}};
  };
  api::LanguageSettings patch = hostSettings();
  patch.query = api::StringRecord{{"v", "2"}};
  const auto bound = api::withLanguage(custom, patch);
  const auto compiled = compileOk(requestFor(languageModel(bound)));
  REQUIRE(compiled.prepared.has_value());
  REQUIRE(compiled.prepared->request.url == "https://api.deepseek.com/v1/chat/completions?v=2");
  REQUIRE(compiled.prepared->request.headers.at("x-version") == "1");
}

TEST_CASE("merges query params and ignores explicit undefined fields across chained with calls", "[api-with]") {
  api::LanguageSettings basePatch = hostSettings();
  basePatch.query = api::StringRecord{{"api-version", "2025-01-01"}};
  const auto base = api::withLanguage(protocol::api(), basePatch);
  api::LanguageSettings tracePatch;
  tracePatch.query = api::StringRecord{{"trace", "1"}};
  const auto traced = api::withLanguage(base, tracePatch);
  api::LanguageSettings metadataPatch;
  metadataPatch.metadataKey = "custom";
  const auto chained = api::withLanguage(traced, metadataPatch);

  const auto compiled = compileOk(requestFor(languageModel(chained)));
  REQUIRE(compiled.prepared.has_value());
  REQUIRE(compiled.prepared->request.url ==
          "https://api.deepseek.com/v1/chat/completions?api-version=2025-01-01&trace=1");
  REQUIRE(api::baseURL(chained.host.baseURL, "m") == std::optional<std::string>("https://api.deepseek.com/v1"));
  REQUIRE(chained.host.metadataKey == std::optional<std::string>("custom"));
}

TEST_CASE("reads an effect base URL when the request is sent and fails on bad settings", "[api-with]") {
  api::LanguageApi lazy = protocol::api();
  lazy.host.baseURL = api::BaseURL(std::function<std::optional<std::string>(const std::string &)>(
      [](const std::string &) -> std::optional<std::string> { return "https://lazy.test/v1"; }));
  const auto lazyModel = languageModel(api::withLanguage(lazy, api::LanguageSettings{}));
  const auto compiled = compileOk(requestFor(lazyModel));
  REQUIRE(compiled.prepared.has_value());
  REQUIRE(compiled.prepared->request.url == "https://lazy.test/v1/chat/completions");

  const auto missingModel = languageModel(protocol::api());
  auto missing = runAwaitable(client::compile(requestFor(missingModel)));
  REQUIRE(!missing.hasValue());
  REQUIRE(std::holds_alternative<schema::InvalidRequest>(missing.error().reason));
  REQUIRE(missing.error().message() == "deepseek/chat-completions needs a baseURL");
}

TEST_CASE("a spread keeps the parent's codec and changes only what it names", "[api-with]") {
  const api::LanguageApi parent = protocol::api();
  api::LanguageApi variant = parent;
  variant.name = "chat-v2";
  variant.wire = std::make_shared<api::LanguageWire>(*parent.wire);
  variant.wire->path = endpoint::path<route::WireJson, route::Request>(std::string("/v2/chat")).path;
  REQUIRE(variant.wire->protocol.id == parent.wire->protocol.id);
  REQUIRE(variant.wire->transport.id == parent.wire->transport.id);

  const auto boundParent = api::withLanguage(parent, hostSettings());
  const auto boundVariant = api::withLanguage(variant, hostSettings());
  const auto parentRequest = requestFor(languageModel(boundParent));
  const auto variantRequest = requestFor(languageModel(boundVariant));
  const auto parentCompiled = runAwaitable(client::compileRequest(parentRequest));
  const auto variantCompiled = runAwaitable(client::compileRequest(variantRequest));
  REQUIRE(parentCompiled.hasValue());
  REQUIRE(variantCompiled.hasValue());
  REQUIRE(variantCompiled.value().api == "chat-v2");
  REQUIRE(variantCompiled.value().body == parentCompiled.value().body);
  const auto compiled = compileOk(variantRequest);
  REQUIRE(compiled.prepared.has_value());
  REQUIRE(compiled.prepared->request.url == "https://api.deepseek.com/v1/v2/chat");
}

TEST_CASE("framing builds the same HTTP transport", "[api-with]") {
  route::HttpInput input;
  input.name = "chat-completions";
  input.protocol = protocol::protocol();
  input.path = endpoint::path<route::WireJson, route::Request>(std::string(protocol::PATH));
  input.framing = route::framing::sse;
  const auto rawFramed = route::http(std::move(input));
  const auto framed = api::withLanguage(rawFramed, hostSettings());

  const auto boundChat = api::withLanguage(protocol::api(), hostSettings());
  const auto framedCompiled = compileOk(requestFor(languageModel(framed), "Reply with exactly: Hello!"));
  const auto chatCompiled = compileOk(requestFor(languageModel(boundChat), "Reply with exactly: Hello!"));
  REQUIRE(framedCompiled.prepared.has_value());
  REQUIRE(chatCompiled.prepared.has_value());
  REQUIRE(framedCompiled.prepared->request == chatCompiled.prepared->request);
}
