#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "schema/oauth_litellm.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::oauth_litellm;
using Credential = credential::Value;

namespace {

credential::Metadata signMetadata() {
  return {
      {"baseURL", "https://proxy.example.com"},
      {"clientID", "client"},
      {"tokenEndpoint", "https://proxy.example.com/token"},
      {"revocationEndpoint", "https://proxy.example.com/revoke"},
      {"resource", "https://proxy.example.com"},
  };
}

Credential oauth(std::optional<credential::Metadata> metadata = std::nullopt) {
  credential::OAuth value;
  value.methodID = "browser";
  value.access = "token";
  value.refresh = "refresh";
  value.expires = 0;
  value.metadata = std::move(metadata);
  return value;
}

ProviderRef provider(std::string id, std::optional<std::string> canonical = std::nullopt) {
  return ProviderRef{std::move(id), std::move(canonical)};
}

}  // namespace

TEST_CASE("only checks browser credentials belonging to a LiteLLM provider") {
  const Credential credential = oauth(signMetadata());
  const Json url = "https://other.example.com";
  CHECK(acceptsLiteLLMToken(credential, url, provider("other")));
  CHECK(acceptsLiteLLMToken(credential, url, provider("staging", "other")));
  CHECK(acceptsLiteLLMToken(credential, Json("https://proxy.example.com/v1"), provider("staging", "litellm")));
  CHECK_FALSE(acceptsLiteLLMToken(credential, url, provider("staging", "litellm")));
}

TEST_CASE("fails closed when a LiteLLM browser sign-in lacks decodable metadata") {
  const Json url = "https://proxy.example.com";
  CHECK_FALSE(acceptsLiteLLMToken(oauth(), url, provider("litellm")));

  credential::Metadata partial{{"baseURL", "https://proxy.example.com"}};
  CHECK_FALSE(acceptsLiteLLMToken(oauth(partial), url, provider("litellm")));

  auto malformed = signMetadata();
  malformed["clientID"] = 42;
  CHECK_FALSE(acceptsLiteLLMToken(oauth(malformed), url, provider("litellm")));
  CHECK_FALSE(acceptsLiteLLMToken(oauth(malformed), url, provider("staging", "litellm")));

  credential::Key key;
  key.key = "sk-key";
  CHECK(acceptsLiteLLMToken(Credential(key), url, provider("litellm")));
}

TEST_CASE("decodes LiteLLM sign-in metadata strictly") {
  const auto base = signMetadata();
  const auto decoded = decodeSignIn(base);
  REQUIRE(decoded.has_value());
  CHECK(decoded->baseURL == "https://proxy.example.com");
  CHECK(decoded->clientID == "client");
  CHECK(decoded->tokenEndpoint == "https://proxy.example.com/token");
  CHECK(decoded->revocationEndpoint == "https://proxy.example.com/revoke");
  CHECK(decoded->resource == "https://proxy.example.com");
  CHECK_FALSE(decoded->userID.has_value());
  CHECK_FALSE(decoded->teamID.has_value());
  CHECK_FALSE(decoded->teamName.has_value());

  auto withOptional = base;
  withOptional["userID"] = "alice";
  withOptional["teamID"] = "team-payments";
  withOptional["teamName"] = "Payments";
  withOptional["ignored"] = Json::object();
  const auto full = decodeSignIn(withOptional);
  REQUIRE(full.has_value());
  CHECK(full->userID == std::optional<std::string>("alice"));
  CHECK(full->teamID == std::optional<std::string>("team-payments"));
  CHECK(full->teamName == std::optional<std::string>("Payments"));

  CHECK_FALSE(decodeSignIn(std::optional<credential::Metadata>{}).has_value());
  CHECK_FALSE(decodeSignIn(Json("not an object")).has_value());
  CHECK_FALSE(decodeSignIn(Json::array()).has_value());

  for (const char *required : {"baseURL", "clientID", "tokenEndpoint", "revocationEndpoint", "resource"}) {
    auto missing = base;
    missing.erase(required);
    CHECK_FALSE(decodeSignIn(missing).has_value());
  }
  for (const char *optional : {"userID", "teamID", "teamName"}) {
    auto nullValue = base;
    nullValue[optional] = nullptr;
    CHECK_FALSE(decodeSignIn(nullValue).has_value());
    auto numberValue = base;
    numberValue[optional] = 7;
    CHECK_FALSE(decodeSignIn(numberValue).has_value());
  }
}

TEST_CASE("accepts matching LiteLLM proxy URLs and ignores non-browser methods") {
  const auto metadata = signMetadata();
  CHECK(acceptsLiteLLMToken(oauth(metadata), Json("https://proxy.example.com/v1/"), provider("litellm")));
  CHECK_FALSE(acceptsLiteLLMToken(oauth(metadata), Json("https://other.example.com/v1"), provider("litellm")));
  CHECK_FALSE(acceptsLiteLLMToken(oauth(metadata), Json(42), provider("litellm")));

  credential::OAuth keyMethod = std::get<credential::OAuth>(oauth(metadata));
  keyMethod.methodID = "key";
  CHECK(acceptsLiteLLMToken(Credential(keyMethod), Json("https://other.example.com"), provider("litellm")));

  credential::OAuth malformedMethod = std::get<credential::OAuth>(oauth());
  malformedMethod.methodID = "device";
  CHECK(acceptsLiteLLMToken(Credential(malformedMethod), Json("https://other.example.com"), provider("litellm")));

  CHECK(acceptsLiteLLMToken(std::nullopt, Json("https://other.example.com"), provider("litellm")));
  CHECK(isLiteLLMProvider(provider("litellm")));
  CHECK(isLiteLLMProvider(provider("staging", "litellm")));
  CHECK_FALSE(isLiteLLMProvider(provider("staging", "other")));
  CHECK_FALSE(isLiteLLMProvider(provider("other")));
}
