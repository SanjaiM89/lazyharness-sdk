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
