#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>

#include "ai/model_inherit.hpp"
#include "ai/provider_package_metadata.hpp"

using lazycode::schema::Json;
using lazycode::schema::provider::Info;
using lazycode::schema::provider::Settings;
using namespace lazycode::ai::model_inherit;
using namespace lazycode::ai::provider_package_metadata;

namespace {

Settings settingsWith(const std::map<std::string, Json> &rest) {
  Settings out;
  out.timeout = 30'000.0;
  out.rest = rest;
  return out;
}

std::map<std::string, Json> bedrockKeys() {
  return {
      {"profile", "p"},
      {"credentials", "c"},
      {"auth", "a"},
      {"accessKeyId", "id"},
      {"secretAccessKey", "secret"},
      {"sessionToken", "token"},
      {"credentialProvider", "provider"},
      {"bearerToken", "bearer"},
      {"endpoint", "https://bedrock.example"},
      {"region", "us-east-1"},
      {"baseURL", "https://target.example"},
  };
}

Info bedrockProvider() {
  Info info;
  info.id = "amazon-bedrock";
  info.package = "@opencode/ai/providers/amazon-bedrock";
  info.settings = settingsWith(bedrockKeys());
  return info;
}

}  // namespace

TEST_CASE("normalizes package specifiers and resolves generated metadata and aliases") {
  CHECK(packageName("@opencode/ai/providers/openai") == "@opencode/ai/providers/openai");
  CHECK(packageName("@opencode-ai/ai/providers/openai") == "@opencode/ai/providers/openai");
  CHECK(packageName("aisdk:@opencode/ai/providers/openai") == "@opencode/ai/providers/openai");
  // The legacy-scope branch returns before the aisdk prefix is stripped.
  CHECK(packageName("aisdk:@opencode-ai/ai/providers/openai") == "@opencode-ai/ai/providers/openai");

  const auto openai = get("@opencode/ai/providers/openai");
  REQUIRE(openai.has_value());
  CHECK(openai->provider == "openai");
  CHECK(openai->api == "responses");
  CHECK(openai->auth == "api-key");

  const auto alias = get("@opencode/ai/providers/openai-compatible-responses");
  REQUIRE(alias.has_value());
  CHECK(alias->provider == "openai-compatible");
  CHECK(alias->api == "responses");
  CHECK(aliases().contains("@opencode/ai/providers/openai-compatible-responses"));
  CHECK(all().contains("@opencode/ai/providers/openai-compatible-responses"));
  CHECK(all().contains("@opencode/ai/providers/openai"));
  CHECK_FALSE(get("@opencode/ai/providers/missing").has_value());
  CHECK_FALSE(get("").has_value());

  CHECK(usesApiKeyAuth(std::optional<std::string>("@opencode/ai/providers/anthropic")));
  CHECK(usesApiKeyAuth(std::optional<std::string>("@opencode/ai/providers/openai")));
  CHECK(usesApiKeyAuth(std::optional<std::string>("aisdk:@opencode/ai/providers/google")));
  CHECK_FALSE(usesApiKeyAuth(std::optional<std::string>("@opencode/ai/providers/amazon-bedrock")));
  CHECK_FALSE(usesApiKeyAuth(std::optional<std::string>("@opencode/ai/providers/google-vertex/gemini")));
  CHECK_FALSE(usesApiKeyAuth(std::optional<std::string>("@opencode/ai/providers/google/images")));
  CHECK_FALSE(usesApiKeyAuth(std::nullopt));

  CHECK(oauthTokenKey("@opencode/ai/providers/google-vertex-messages") == "apiKey");
  CHECK(oauthTokenKey("@opencode/ai/providers/google-vertex/transcriptions") == "accessToken");
  CHECK(oauthTokenKey("@opencode/ai/providers/anthropic") == "authToken");
  CHECK(oauthTokenKey("@opencode/ai/providers/openai") == "apiKey");
}

TEST_CASE("inheritedSettings returns provider settings for non-Bedrock providers and missing settings") {
  CHECK_FALSE(inheritedSettings(std::nullopt, std::nullopt).has_value());

  Info noSettings;
  noSettings.id = "amazon-bedrock";
  noSettings.package = "@opencode/ai/providers/amazon-bedrock";
  CHECK_FALSE(inheritedSettings(noSettings, std::nullopt).has_value());

  Info provider;
  provider.id = "openai";
  provider.package = "@opencode/ai/providers/openai/chat";
  provider.settings = settingsWith({{"baseURL", "https://openai.example"}, {"region", "keep"}});
  const auto inherited = inheritedSettings(provider, std::nullopt);
  REQUIRE(inherited.has_value());
  CHECK(inherited->rest == provider.settings->rest);
  CHECK(inherited->timeout == provider.settings->timeout);

  // Canonical amazon-bedrock also triggers the Bedrock check, even when id differs,
  // but a companion package still counts as Bedrock and keeps settings unchanged.
  Info alias;
  alias.id = "custom-alias";
  alias.canonical = "amazon-bedrock";
  alias.package = "@opencode/ai/providers/amazon-bedrock/mantle";
  alias.settings = settingsWith(bedrockKeys());
  const auto kept = inheritedSettings(alias, std::nullopt);
  REQUIRE(kept.has_value());
  CHECK(kept->rest == alias.settings->rest);
}

TEST_CASE("Bedrock aliases drop legacy AWS settings for regional targets and keep region for Alibaba") {
  const auto provider = bedrockProvider();

  // Generic OpenAI-compatible transcription target: all bedrock keys including region are omitted.
  const auto regional = inheritedSettings(provider, "@opencode/ai/providers/openai-compatible/transcriptions");
  REQUIRE(regional.has_value());
  CHECK_FALSE(regional->rest.contains("profile"));
  CHECK_FALSE(regional->rest.contains("credentials"));
  CHECK_FALSE(regional->rest.contains("auth"));
  CHECK_FALSE(regional->rest.contains("accessKeyId"));
  CHECK_FALSE(regional->rest.contains("secretAccessKey"));
  CHECK_FALSE(regional->rest.contains("sessionToken"));
  CHECK_FALSE(regional->rest.contains("credentialProvider"));
  CHECK_FALSE(regional->rest.contains("bearerToken"));
  CHECK_FALSE(regional->rest.contains("endpoint"));
  CHECK_FALSE(regional->rest.contains("region"));
  CHECK(regional->rest.at("baseURL") == "https://target.example");
  CHECK(regional->timeout == std::optional<lazycode::schema::provider::Timeout>(30'000.0));

  // Alibaba needs region to select its endpoint, so only region survives the AWS settings list.
  const auto alibaba = inheritedSettings(provider, "@opencode/ai/providers/alibaba/chat");
  REQUIRE(alibaba.has_value());
  CHECK(alibaba->rest.size() == 2);
  CHECK(alibaba->rest.at("region") == "us-east-1");
  CHECK(alibaba->rest.at("baseURL") == "https://target.example");
  CHECK_FALSE(alibaba->rest.contains("profile"));
  CHECK_FALSE(alibaba->rest.contains("secretAccessKey"));

  // The transcription wire-protocol entrypoint maps to the generic transcription package.
  const auto mapped = inheritedSettings(provider, "@opencode/ai/protocols/openai-transcription");
  REQUIRE(mapped.has_value());
  CHECK_FALSE(mapped->rest.contains("region"));
  CHECK_FALSE(mapped->rest.contains("profile"));
  CHECK(mapped->rest.contains("baseURL"));
}

TEST_CASE("Bedrock aliases keep settings for Bedrock targets, custom packages and explicit empty specifiers") {
  const auto provider = bedrockProvider();

  const auto sameBedrock = inheritedSettings(provider, "@opencode/ai/providers/amazon-bedrock/mantle/chat");
  REQUIRE(sameBedrock.has_value());
  CHECK(sameBedrock->rest == provider.settings->rest);

  const auto custom = inheritedSettings(provider, "@acme/custom-provider");
  REQUIRE(custom.has_value());
  CHECK(custom->rest == provider.settings->rest);

  // A package recognized only after aisdk/legacy scope normalization still resolves.
  const auto normalized = inheritedSettings(provider, "aisdk:@opencode/ai/providers/alibaba/chat");
  REQUIRE(normalized.has_value());
  CHECK(normalized->rest.contains("region"));
  CHECK_FALSE(normalized->rest.contains("profile"));

  // An explicit empty specifier is used rather than falling back to the provider package.
  const auto empty = inheritedSettings(provider, std::string());
  REQUIRE(empty.has_value());
  CHECK(empty->rest == provider.settings->rest);
}
