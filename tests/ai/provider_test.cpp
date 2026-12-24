#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <variant>

#include "ai/api.hpp"
#include "ai/auth_source.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/route/wire.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace ais = lazycode::ai::schema;
namespace provider = lazycode::ai::provider;
using lazycode::schema::Json;

api::LanguageApi chatApi() {
  api::LanguageApi value;
  value.name = "chat-completions";
  value.host.baseURL = api::BaseURL(std::string("https://api.test/v1"));
  value.wire = std::make_shared<api::LanguageWire>();
  value.wire->transport.id = "http-json";
  return value;
}

provider::Input declaration() {
  provider::Input input;
  input.id = "host";
  input.apis.byKind[api::Kind::language] = {chatApi()};
  return input;
}

}  // namespace

TEST_CASE("builds a language model from a declared API", "[provider]") {
  auto factory = provider::make(declaration());
  REQUIRE(factory);
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("sk-test")};
  settings.baseURL = "https://llm.test/v1";
  settings.native = Json{{"reasoning_effort", "high"}};
  auto built = factory.value()(settings);
  REQUIRE(built);

  auto model = built.value().language("gpt-x");
  REQUIRE(model);
  REQUIRE(model.value().kind == api::Kind::language);
  REQUIRE(model.value().id == "gpt-x");
  REQUIRE(model.value().provider == "host");
  REQUIRE(model.value().auth.type == lazycode::ai::auth_source::Source::Type::key);
  REQUIRE(lazycode::ai::Secret::value(*model.value().auth.key) == "sk-test");
  REQUIRE(api::baseURL(model.value().language->api.host.baseURL, "gpt-x") ==
          std::optional<std::string>("https://llm.test/v1"));
  REQUIRE(model.value().language->options->native == std::optional<Json>(Json{{"reasoning_effort", "high"}}));
}

TEST_CASE("apiKey false sends no credential", "[provider]") {
  auto factory = provider::make(declaration());
  REQUIRE(factory);
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{false};
  auto built = factory.value()(settings);
  REQUIRE(built);
  auto model = built.value().language("gpt-x");
  REQUIRE(model);
  REQUIRE(model.value().auth.type == lazycode::ai::auth_source::Source::Type::none);
}

TEST_CASE("rejects duplicate API names", "[provider]") {
  provider::Input input = declaration();
  input.apis.byKind[api::Kind::language].push_back(chatApi());
  auto factory = provider::make(input);
  REQUIRE(!factory.hasValue());
  REQUIRE(ais::tag(factory.error().reason) == "ProviderConfiguration");
}

TEST_CASE("rejects a kind the provider does not serve", "[provider]") {
  auto factory = provider::make(declaration());
  REQUIRE(factory);
  auto built = factory.value()(provider::Settings{});
  REQUIRE(built);
  auto model = built.value().build(api::Kind::image, "img", std::nullopt);
  REQUIRE(!model.hasValue());
  REQUIRE(ais::tag(model.error().reason) == "Unsupported");
}

TEST_CASE("requires a base URL when the provider declares it", "[provider]") {
  provider::Input input = declaration();
  input.requireBaseURL = true;
  auto factory = provider::make(input);
  REQUIRE(factory);
  auto built = factory.value()(provider::Settings{});
  REQUIRE(built);
  auto model = built.value().language("gpt-x");
  REQUIRE(!model.hasValue());
  REQUIRE(ais::tag(model.error().reason) == "ProviderConfiguration");
}

TEST_CASE("a provider setting can name the host", "[provider]") {
  provider::Input input = declaration();
  input.idFromSettings = true;
  auto factory = provider::make(input);
  REQUIRE(factory);
  provider::Settings settings;
  settings.provider = "custom-id";
  auto built = factory.value()(settings);
  REQUIRE(built);
  REQUIRE(built.value().id == "custom-id");
  auto model = built.value().language("gpt-x");
  REQUIRE(model);
  REQUIRE(model.value().provider == "custom-id");
}

TEST_CASE("lists the bundled models", "[provider]") {
  provider::Input input = declaration();
  input.catalog = Json{{"chat-completions", {{"gpt-x", Json::object()}, {"gpt-y", Json::object()}}}};
  auto factory = provider::make(input);
  REQUIRE(factory);
  auto built = factory.value()(provider::Settings{});
  REQUIRE(built);
  REQUIRE(built.value().models.size() == 2);
  REQUIRE(std::find(built.value().models.begin(), built.value().models.end(), "gpt-x") !=
          built.value().models.end());
}

TEST_CASE("a bundled catalog entry supplies capabilities, limits, cost and modalities", "[provider]") {
  provider::Input input = declaration();
  input.catalog = Json::parse(R"({
    "chat-completions": {
      "gpt-x": {
        "capabilities": {
          "tools": {"supported": true, "choice": ["auto", "tool"], "updates": ["add", "remove"]},
          "reasoning": {"supported": true, "default": {"type": "effort", "value": "high"}, "effort": ["low", "high"]},
          "cache": {"explicit": {"ttl": ["5m", "1h"], "maxBreakpoints": 4, "targets": ["tools", "system"]}},
          "temperature": false
        },
        "compatibility": {"reasoningField": "reasoning_content", "maxTokensField": "max_tokens"},
        "limits": {"context": 200000, "output": 64000},
        "cost": {
          "text": {
            "input": {"price": 3, "cache": {"read": 0.3, "write": {"1h": 6, "5m": 3.75}}},
            "output": {"price": 15}
          },
          "webSearch": {"price": 10},
          "multipliers": [{"when": {"batch": {"equals": true}}, "factor": {"text": 0.5}}]
        },
        "modalities": {"input": ["text", "image/png"], "output": ["text"]}
      }
    }
  })");
  auto factory = provider::make(input);
  REQUIRE(factory);
  auto built = factory.value()(provider::Settings{});
  REQUIRE(built);
  auto model = built.value().language("gpt-x");
  REQUIRE(model);
  const auto &fields = *model.value().language;
  REQUIRE(fields.capabilities.has_value());
  REQUIRE(fields.capabilities->tools->choice == std::optional<std::vector<std::string>>({"auto", "tool"}));
  REQUIRE(fields.capabilities->reasoning->default_->type == "effort");
  REQUIRE(fields.capabilities->reasoning->default_->value == Json("high"));
  REQUIRE(fields.capabilities->cache.has_value());
  const auto &cache = std::get<ais::Capabilities::Cache>(*fields.capabilities->cache);
  REQUIRE(std::get<ais::Capabilities::CacheExplicit>(*cache.explicit_).maxBreakpoints ==
          std::optional<double>(4));
  REQUIRE(fields.capabilities->temperature == std::optional<bool>(false));

  REQUIRE(fields.compatibility.has_value());
  REQUIRE(fields.compatibility->reasoningField == std::optional<std::string>("reasoning_content"));
  REQUIRE(fields.compatibility->maxTokensField ==
          std::optional<lazycode::schema::model_compatibility::MaxTokensField>(
              lazycode::schema::model_compatibility::MaxTokensField::max_tokens));
  REQUIRE(fields.limits == ais::Limits{.context = 200000, .output = 64000});
  REQUIRE(fields.modalities == ais::Modalities{.input = {"text", "image/png"}, .output = {"text"}});
  REQUIRE(fields.cost.has_value());
  REQUIRE(fields.cost->text->input->price == 3);
  REQUIRE(fields.cost->text->output->price == 15);
  const auto &write = *fields.cost->text->input->cache->write;
  const auto &lifetimes = std::get<std::vector<std::pair<std::string, double>>>(write);
  REQUIRE(lifetimes.size() == 2);
  REQUIRE(lifetimes[0].first == "5m");
  REQUIRE(lifetimes[1].first == "1h");
  REQUIRE(fields.cost->webSearch == std::optional<Json>(Json{{"price", 10}}));
}

TEST_CASE("capabilities may disable caching and catalog facts are absent for unknown models", "[provider]") {
  provider::Input input = declaration();
  input.catalog = Json{{"chat-completions", {{"cached", Json{{"capabilities", {{"cache", false}}}}}}}};
  auto factory = provider::make(input);
  REQUIRE(factory);
  auto built = factory.value()(provider::Settings{});
  REQUIRE(built);
  auto cached = built.value().language("cached");
  REQUIRE(cached);
  REQUIRE(cached.value().language->capabilities->cache ==
          std::optional<std::variant<bool, ais::Capabilities::Cache>>(false));
  auto unknown = built.value().language("unknown");
  REQUIRE(unknown);
  REQUIRE(!unknown.value().language->capabilities.has_value());
  REQUIRE(!unknown.value().language->limits.has_value());
}

TEST_CASE("metadata keys prefer the API, then the provider input, then the provider id", "[provider]") {
  provider::Input withApi = declaration();
  withApi.metadataKey = "shared";
  std::get<api::LanguageApi>(withApi.apis.byKind[api::Kind::language][0]).host.metadataKey = "own";
  auto ownFactory = provider::make(withApi);
  REQUIRE(ownFactory);
  auto ownProvider = ownFactory.value()(provider::Settings{});
  REQUIRE(ownProvider);
  auto own = ownProvider.value().language("m");
  REQUIRE(own);
  REQUIRE(own.value().language->api.host.metadataKey == std::optional<std::string>("own"));

  provider::Input withInput = declaration();
  withInput.metadataKey = "shared";
  auto inputFactory = provider::make(withInput);
  REQUIRE(inputFactory);
  auto inputProvider = inputFactory.value()(provider::Settings{});
  REQUIRE(inputProvider);
  auto shared = inputProvider.value().language("m");
  REQUIRE(shared);
  REQUIRE(shared.value().language->api.host.metadataKey == std::optional<std::string>("shared"));

  auto plainFactory = provider::make(declaration());
  REQUIRE(plainFactory);
  auto plainProvider = plainFactory.value()(provider::Settings{});
  REQUIRE(plainProvider);
  auto plain = plainProvider.value().language("m");
  REQUIRE(plain);
  REQUIRE(plain.value().language->api.host.metadataKey == std::optional<std::string>("host"));
}

TEST_CASE("entrypoint ignores a bundled catalog and rejects unknown API names", "[provider]") {
  provider::Input input = declaration();
  api::LanguageApi second = chatApi();
  second.name = "responses";
  input.apis.byKind[api::Kind::language].push_back(second);
  input.catalog = Json{{"responses", {{"m", Json{{"limits", {{"context", 7}}}}}}}};
  auto factory = provider::make(input);
  REQUIRE(factory);
  auto selected = provider::entrypoint(factory.value(), "m", provider::Settings{});
  REQUIRE(selected);
  REQUIRE(selected.value().language->api.name == "chat-completions");
  REQUIRE(!selected.value().language->limits.has_value());

  auto named = provider::entrypoint(factory.value(), "m", provider::Settings{}, std::string("responses"));
  REQUIRE(named);
  REQUIRE(named.value().language->api.name == "responses");
  REQUIRE(!named.value().language->limits.has_value());

  auto missing = provider::entrypoint(factory.value(), "m", provider::Settings{}, std::string("nope"));
  REQUIRE(!missing.hasValue());
  REQUIRE(ais::tag(missing.error().reason) == "Unsupported");
}

TEST_CASE("empty headers and body do not create empty HTTP options", "[provider]") {
  auto factory = provider::make(declaration());
  REQUIRE(factory);
  provider::Settings settings;
  settings.headers = std::map<std::string, std::string>{};
  settings.body = Json::object();
  auto built = factory.value()(settings);
  REQUIRE(built);
  auto model = built.value().language("m");
  REQUIRE(model);
  REQUIRE(!model.value().language->options.has_value());
}
