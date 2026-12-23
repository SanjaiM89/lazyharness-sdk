#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/schema/options.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace model = lazycode::ai::model;

api::LanguageApi chatApi(std::optional<std::string> baseURL = std::nullopt) {
  api::LanguageApi out;
  out.name = "chat-completions";
  if (baseURL) out.host.baseURL = api::BaseURL(std::move(*baseURL));
  out.host.metadataKey = "openai";
  out.host.nativeKeys = {"reasoningEffort"};
  return out;
}

}  // namespace

TEST_CASE("api kinds round-trip through their wire names", "[model]") {
  for (const auto kind : {api::Kind::language, api::Kind::image, api::Kind::speech,
                          api::Kind::transcription, api::Kind::video, api::Kind::decision,
                          api::Kind::embedding}) {
    REQUIRE(api::kindFromString(api::toString(kind)) == std::optional<api::Kind>(kind));
  }
  REQUIRE(!api::kindFromString("bogus").has_value());
}

TEST_CASE("by-model defaults are fixed or resolved per model", "[model]") {
  api::ByModel<std::string> fixed;
  fixed.fixed = "https://fixed.test";
  REQUIRE(!fixed.isFunction());
  REQUIRE(api::byModel(fixed, "any-model") == std::optional<std::string>("https://fixed.test"));

  api::ByModel<std::string> dynamic;
  dynamic.byID = [](const std::string &id) -> std::optional<std::string> {
    return id == "known" ? std::optional<std::string>("https://" + id + ".test") : std::nullopt;
  };
  REQUIRE(dynamic.isFunction());
  REQUIRE(api::byModel(dynamic, "known") == std::optional<std::string>("https://known.test"));
  REQUIRE(!api::byModel(dynamic, "unknown").has_value());
}

TEST_CASE("base urls and max values resolve for a model", "[model]") {
  REQUIRE(api::baseURL(api::BaseURL("https://fixed.test/v1"), "m") ==
          std::optional<std::string>("https://fixed.test/v1"));
  api::BaseURL dynamic = std::function<std::optional<std::string>(const std::string &)>(
      [](const std::string &id) -> std::optional<std::string> { return "https://" + id + ".test"; });
  REQUIRE(api::baseURL(dynamic, "m1") == std::optional<std::string>("https://m1.test"));
  REQUIRE(!api::baseURL(std::nullopt, "m1").has_value());

  api::ByModel<std::size_t> batch;
  batch.byID = [](const std::string &id) -> std::optional<std::size_t> {
    return id == "large" ? std::optional<std::size_t>(2048) : std::nullopt;
  };
  REQUIRE(api::maxValues(batch, "large") == std::optional<std::size_t>(2048));
  REQUIRE(!api::maxValues(batch, "small").has_value());
  REQUIRE(!api::maxValues(std::nullopt, "large").has_value());
}

TEST_CASE("models are recognized by kind and their kind's fields", "[model]") {
  model::Model language;
  language.kind = api::Kind::language;
  language.id = "gpt-4o-mini";
  language.provider = "openai";
  language.auth.type = lazycode::ai::auth_source::Source::Type::env;
  language.auth.vars = {"OPENAI_API_KEY"};
  language.language = model::LanguageFields{.api = chatApi("https://api.openai.test/v1")};
  language.language->capabilities = lazycode::ai::schema::Capabilities{
      .tools = lazycode::ai::schema::Capabilities::Tools{.supported = true}};
  language.language->limits = lazycode::ai::schema::Limits{.context = 128000, .output = 16384};

  REQUIRE(model::isModel(language, api::Kind::language));
  REQUIRE(!model::isModel(language, api::Kind::image));
  REQUIRE(api::baseURL(language.language->api.host.baseURL, "gpt-4o-mini") ==
          std::optional<std::string>("https://api.openai.test/v1"));
  REQUIRE(language.language->api.host.nativeKeys == std::vector<std::string>{"reasoningEffort"});
  REQUIRE(language.language->capabilities->tools.has_value());
  REQUIRE(language.language->capabilities->tools->supported == std::optional<bool>(true));
  REQUIRE(language.language->limits->context == std::optional<double>(128000));

  model::Model image;
  image.kind = api::Kind::image;
  image.id = "gpt-image-1";
  image.provider = "openai";
  api::MediaApi imageApi;
  imageApi.name = "openai-images";
  imageApi.kind = api::Kind::image;
  image.deployment = model::Deployment{.api = imageApi};

  REQUIRE(model::isModel(image, api::Kind::image));
  REQUIRE(!model::isModel(image, api::Kind::language));

  // A deployment record whose API serves another kind is not that kind.
  model::Model mismatch;
  mismatch.kind = api::Kind::image;
  mismatch.deployment = model::Deployment{.api = imageApi};
  mismatch.kind = api::Kind::video;
  REQUIRE(!model::isModel(mismatch, api::Kind::video));
  REQUIRE(!model::isModel(mismatch, api::Kind::image));

  // A language model record without its fields is not a language model.
  model::Model bare;
  bare.kind = api::Kind::language;
  REQUIRE(!model::isModel(bare, api::Kind::language));
}
