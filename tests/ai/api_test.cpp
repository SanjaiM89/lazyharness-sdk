#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>

#include "ai/api.hpp"
#include "ai/schema/options.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace ais = lazycode::ai::schema;

api::LanguageApi languageApi() {
  api::LanguageApi out;
  out.name = "chat-completions";
  out.host.baseURL = api::BaseURL(std::string("https://api.test/v1"));
  ais::RequestOptions options;
  options.temperature = 1;
  options.maxTokens = 100;
  out.options = options;
  out.capabilities = ais::Capabilities{.tools = ais::Capabilities::Tools{.supported = true}};
  out.compatibility = ais::LanguageModelCompatibility{.reasoningField = "reasoning_content", .requireReasoning = true};
  return out;
}

}  // namespace

TEST_CASE("merges header records with the later value winning", "[api]") {
  REQUIRE(!api::mergeRecord(std::nullopt, std::nullopt).has_value());
  REQUIRE(api::mergeRecord(std::nullopt, api::StringRecord{{"a", "1"}}) ==
          std::optional<api::StringRecord>(api::StringRecord{{"a", "1"}}));
  REQUIRE(api::mergeRecord(api::StringRecord{{"a", "1"}}, std::nullopt) ==
          std::optional<api::StringRecord>(api::StringRecord{{"a", "1"}}));
  const auto merged = api::mergeRecord(api::StringRecord{{"a", "1"}, {"b", "2"}},
                                      api::StringRecord{{"b", "3"}, {"c", "4"}});
  REQUIRE(merged == std::optional<api::StringRecord>(api::StringRecord{{"a", "1"}, {"b", "3"}, {"c", "4"}}));
}

TEST_CASE("merges by-model defaults once or per model", "[api]") {
  api::ByModel<std::string> base;
  base.fixed = "base";
  api::ByModel<std::string> next;
  next.fixed = "next";
  const auto fixed = api::mergeByModel<std::string>(
      base, next, [](const std::optional<std::string> &a, const std::optional<std::string> &b) { return b ? b : a; });
  REQUIRE(!fixed.isFunction());
  REQUIRE(fixed.at("any") == std::optional<std::string>("next"));

  api::ByModel<std::string> dynamic;
  dynamic.byID = [](const std::string &id) -> std::optional<std::string> {
    return id == "known" ? std::optional<std::string>(id) : std::nullopt;
  };
  const auto mixed = api::mergeByModel<std::string>(
      base, dynamic, [](const std::optional<std::string> &a, const std::optional<std::string> &b) { return b ? b : a; });
  REQUIRE(mixed.isFunction());
  REQUIRE(mixed.at("known") == std::optional<std::string>("known"));
  REQUIRE(mixed.at("other") == std::optional<std::string>("base"));
}

TEST_CASE("language API `with` merges host settings and model defaults", "[api]") {
  api::LanguageApi self = languageApi();
  api::LanguageSettings patch;
  patch.baseURL = "https://other.test/v1";
  patch.query = api::StringRecord{{"trace", "1"}};
  ais::RequestOptions patchOptions;
  patchOptions.temperature = 2;
  patch.options = patchOptions;
  patch.capabilities = ais::Capabilities{.tools = ais::Capabilities::Tools{.strict = true}};
  patch.compatibility = ais::LanguageModelCompatibility{.requireSignature = true};

  self.query = api::StringRecord{{"keep", "1"}};
  const auto merged = api::withLanguage(self, patch);

  REQUIRE(api::baseURL(merged.host.baseURL, "m") == std::optional<std::string>("https://other.test/v1"));
  REQUIRE(merged.query == std::optional<api::StringRecord>(api::StringRecord{{"keep", "1"}, {"trace", "1"}}));
  const auto options = api::byModel(*merged.options, "m");
  const auto capabilities = api::byModel(*merged.capabilities, "m");
  const auto compatibility = api::byModel(*merged.compatibility, "m");
  REQUIRE(options->temperature == std::optional<double>(2));
  // Unset fields keep the API's.
  REQUIRE(options->maxTokens == std::optional<double>(100));
  REQUIRE(capabilities->tools->supported == std::optional<bool>(true));
  REQUIRE(capabilities->tools->strict == std::optional<bool>(true));
  REQUIRE(compatibility->reasoningField == std::optional<std::string>("reasoning_content"));
  REQUIRE(compatibility->requireReasoning == std::optional<bool>(true));
  REQUIRE(compatibility->requireSignature == std::optional<bool>(true));
}

TEST_CASE("media API `with` merges headers and host settings", "[api]") {
  api::MediaApi self;
  self.name = "images";
  self.kind = api::Kind::image;
  self.headers = api::StringRecord{{"x-base", "1"}};
  api::MediaSettings patch;
  patch.headers = api::StringRecord{{"x-call", "2"}};
  patch.query = api::StringRecord{{"q", "v"}};
  patch.metadataKey = "openai";
  const auto merged = api::withMedia(self, patch);
  REQUIRE(merged.headers == std::optional<api::StringRecord>(api::StringRecord{{"x-base", "1"}, {"x-call", "2"}}));
  REQUIRE(merged.query == std::optional<api::StringRecord>(api::StringRecord{{"q", "v"}}));
  REQUIRE(merged.host.metadataKey == std::optional<std::string>("openai"));
}

TEST_CASE("decision API `with` merges compatibility field by field", "[api]") {
  api::DecisionApi self;
  self.name = "decision";
  self.compatibility =
      api::DecisionModelCompatibility{.mediaInput = lazycode::schema::model_compatibility::MediaInput::assets};
  api::DecisionSettings patch;
  patch.headers = api::StringRecord{{"x", "y"}};
  auto merged = api::withDecision(self, patch);
  REQUIRE(merged.compatibility->mediaInput ==
          std::optional<lazycode::schema::model_compatibility::MediaInput>(
              lazycode::schema::model_compatibility::MediaInput::assets));
  REQUIRE(merged.headers == std::optional<api::StringRecord>(api::StringRecord{{"x", "y"}}));

  patch.compatibility =
      api::DecisionModelCompatibility{.mediaInput = lazycode::schema::model_compatibility::MediaInput::root};
  merged = api::withDecision(self, patch);
  REQUIRE(merged.compatibility->mediaInput ==
          std::optional<lazycode::schema::model_compatibility::MediaInput>(
              lazycode::schema::model_compatibility::MediaInput::root));
}

TEST_CASE("embedding API `with` merges max values into by-model defaults", "[api]") {
  api::EmbeddingApi self;
  self.name = "embeddings";
  api::EmbeddingSettings patch;
  patch.maxValues = 8;
  auto merged = api::withEmbedding(self, patch);
  REQUIRE(merged.maxValues.has_value());
  REQUIRE(!merged.maxValues->isFunction());
  REQUIRE(api::maxValues(merged.maxValues, "m") == std::optional<std::size_t>(8));
}
