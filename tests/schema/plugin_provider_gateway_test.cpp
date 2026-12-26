#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/plugin_provider_gateway.hpp"
#include "util/hash.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::plugin_provider_gateway;

namespace {

using LookupMap = std::map<std::pair<std::string, std::string>, ModelRecord>;

ModelLookup lookupFrom(const LookupMap &entries, std::vector<std::string> *calls = nullptr) {
  return [entries, calls](const std::string &providerID, const std::string &modelID) -> std::optional<ModelRecord> {
    if (calls) calls->push_back(providerID + ":" + modelID);
    const auto found = entries.find({providerID, modelID});
    if (found == entries.end()) return std::nullopt;
    return found->second;
  };
}

identity::Error tokenError() {
  return identity::TokenError{.identity = "work", .name = "Work", .detail = "expired"};
}

}  // namespace

TEST_CASE("provider gateway fingerprint delegates to the shared cache hash", "[provider-gateway-plugin]") {
  const std::string expected = lazycode::util::hash::sha256("sk-secret").substr(0, 16);
  CHECK(fingerprint("sk-secret") == expected);
  CHECK(fingerprint("sk-secret") == fingerprint(std::optional<std::string>("sk-secret")));
  CHECK(fingerprint(std::optional<std::string>{}) == "");
  CHECK(fingerprint("") == "");
}

TEST_CASE("provider gateway catalogModel checks prefixed, aliased, maker and bare catalogs in order",
          "[provider-gateway-plugin]") {
  LookupMap entries;
  entries[{"gemini", "gemini/other"}] = ModelRecord{true};
  entries[{"google", "gemini/x"}] = ModelRecord{false};
  entries[{"openai", "x"}] = ModelRecord{true};
  std::vector<std::string> calls;
  const auto lookup = lookupFrom(entries, &calls);

  // alias gemini -> google: disabled google hit skipped, then maker openai
  // receives the bare candidate.
  auto found = catalogModel(lookup, "gemini/x", "gateway");
  REQUIRE(found.has_value());
  CHECK(found->enabled);
  CHECK(calls == std::vector<std::string>{"google:gemini/x", "openai:gemini/x", "anthropic:gemini/x", "xai:gemini/x",
                                          "mistral:gemini/x", "deepseek:gemini/x", "google:x", "openai:x"});

  // Direct catalog prefix retains the catalog ID and strips the prefix for bare.
  entries[{"amazon-bedrock", "anthropic/claude"}] = ModelRecord{true};
  calls.clear();
  found = catalogModel(lookupFrom(entries, &calls), "budget/anthropic/claude", "self");
  // "budget" names no known alias, so it is used as the catalog itself.
  CHECK_FALSE(found.has_value());
  CHECK(calls == std::vector<std::string>{
                    "budget:budget/anthropic/claude", "openai:budget/anthropic/claude",
                    "anthropic:budget/anthropic/claude", "google:budget/anthropic/claude",
                    "xai:budget/anthropic/claude", "mistral:budget/anthropic/claude",
                    "deepseek:budget/anthropic/claude", "budget:anthropic/claude", "openai:anthropic/claude",
                    "anthropic:anthropic/claude", "google:anthropic/claude", "xai:anthropic/claude",
                    "mistral:anthropic/claude", "deepseek:anthropic/claude"});

  // Alias bedrock -> amazon-bedrock.
  entries[{"amazon-bedrock", "claude"}] = ModelRecord{true};
  found = catalogModel(lookupFrom(entries), "bedrock/claude", "gateway");
  REQUIRE(found.has_value());
  // Maker "anthropic" is also checked for the bare candidate if prefix catalog misses.
  entries[{"anthropic", "claude"}] = ModelRecord{true};
  found = catalogModel(lookupFrom(entries), "bedrock/claude", "gateway");
  REQUIRE(found.has_value());

  // @<slug>/ prefix names no catalog, and self is never consulted.
  entries.clear();
  entries[{"anthropic", "@slug/model"}] = ModelRecord{true};
  CHECK(catalogModel(lookupFrom(entries), "@slug/model", "gateway").has_value());
  CHECK_FALSE(catalogModel(lookupFrom(entries), "@slug/model", "anthropic").has_value());
  CHECK(calls.size() > 0);

  // Without a slash only the full ID is tried, across makers except self.
  entries.clear();
  entries[{"openai", "plain"}] = ModelRecord{true};
  CHECK(catalogModel(lookupFrom(entries), "plain", "anthropic").has_value());
  CHECK_FALSE(catalogModel(lookupFrom(entries), "plain", "openai").has_value());
}

TEST_CASE("provider gateway chatAuth uses named identity headers and never a key", "[provider-gateway-plugin]") {
  bool activeCalled = false;
  auto active = [&](const std::string &) {
    activeCalled = true;
    return ActiveCredential{.connection = std::nullopt,
                            .credential = credential::Key{.key = "should-not-be-used", .metadata = std::nullopt}};
  };

  IdentityService identities{
      .token = [](const std::string &identity) {
        return lazycode::Result<std::string, identity::Error>::ok("tok-" + identity);
      },
      .headers = [](const std::optional<Headers> &) {
        return lazycode::Result<std::optional<Headers>, identity::Error>::ok(
            std::optional<Headers>{{{"X-Filled", "yes"}}});
      },
  };
  const ChatAuthInput input{
      .integrationID = "openai",
      .identity = "work",
      .headers = {{"X-Request", "1"}},
      .apiKey = "api-key",
  };
  const auto result = chatAuth(input, identities, active);
  REQUIRE(result.hasValue());
  CHECK_FALSE(activeCalled);
  CHECK_FALSE(result.value().connection.has_value());
  CHECK(result.value().secret == "identity:work");
  CHECK(result.value().headers == Headers({{"X-Filled", "yes"}, {"Authorization", "Bearer tok-work"}}));

  // When headers reference the identity, requestHeaders returns the filled
  // headers untouched (no bearer added).
  IdentityService filledOnly{
      .token = identities.token,
      .headers = [](const std::optional<Headers> &) {
        return lazycode::Result<std::optional<Headers>, identity::Error>::ok(
            std::optional<Headers>{{{"Authorization", "Bearer filled"}}});
      },
  };
  ChatAuthInput referenced = input;
  referenced.headers = {{"Authorization", "{identity:work}"}};
  const auto filledResult = chatAuth(referenced, filledOnly, active);
  REQUIRE(filledResult.hasValue());
  CHECK(filledResult.value().headers == Headers({{"Authorization", "Bearer filled"}}));

  // Identity errors propagate.
  IdentityService failingToken{
      .token = [](const std::string &) {
        return lazycode::Result<std::string, identity::Error>::err(tokenError());
      },
      .headers = identities.headers,
  };
  const auto tokenResult = chatAuth(input, failingToken, active);
  REQUIRE_FALSE(tokenResult.hasValue());
  CHECK(std::holds_alternative<identity::TokenError>(tokenResult.error()));

  IdentityService failingHeaders{
      .token = identities.token,
      .headers = [](const std::optional<Headers> &) {
        return lazycode::Result<std::optional<Headers>, identity::Error>::err(tokenError());
      },
  };
  const auto headersResult = chatAuth(input, failingHeaders, active);
  REQUIRE_FALSE(headersResult.hasValue());
  CHECK(std::holds_alternative<identity::TokenError>(headersResult.error()));
}

TEST_CASE("provider gateway chatAuth selects active key, sign-in or apiKey and bearer headers",
          "[provider-gateway-plugin]") {
  IdentityService identities{
      .token = [](const std::string &) {
        return lazycode::Result<std::string, identity::Error>::ok("unused");
      },
      .headers = [](const std::optional<Headers> &) {
        return lazycode::Result<std::optional<Headers>, identity::Error>::ok(
            std::optional<Headers>{{{"X-Base", "v"}}});
      },
  };
  const ChatAuthInput input{
      .integrationID = "openrouter",
      .identity = std::nullopt,
      .headers = {{"X-Req", "a"}},
      .apiKey = "fallback",
  };
  const auto keyHash = lazycode::util::hash::sha256("active-key").substr(0, 16);

  // Active key credential wins over apiKey, connection is preserved.
  connection::CredentialInfo connectionInfo{.id = "cred1", .label = "Key", .method = connection::Method::key};
  ActiveCredential activeKey{
      .connection = connection::Info{connectionInfo},
      .credential = credential::Key{.key = "active-key", .metadata = std::nullopt},
  };
  auto result = chatAuth(input, identities, [&](const std::string &id) {
    CHECK(id == "openrouter");
    return activeKey;
  });
  REQUIRE(result.hasValue());
  CHECK(result.value().connection == activeKey.connection);
  CHECK(result.value().secret == keyHash);
  CHECK(result.value().headers ==
        Headers({{"Authorization", "Bearer active-key"}, {"X-Base", "v"}}));

  // Active OAuth credential uses access token and "sign-in" secret.
  ActiveCredential activeOAuth{
      .connection = std::nullopt,
      .credential = credential::OAuth{.methodID = "oauth", .refresh = "r", .access = "access",
                                      .expires = 0, .metadata = std::nullopt},
  };
  result = chatAuth(input, identities, [&](const std::string &) { return activeOAuth; });
  REQUIRE(result.hasValue());
  CHECK(result.value().secret == "sign-in");
  CHECK(result.value().headers == Headers({{"Authorization", "Bearer access"}, {"X-Base", "v"}}));

  // External credential falls back to apiKey.
  ActiveCredential activeExternal{
      .connection = std::nullopt,
      .credential = credential::External{.methodID = "external", .metadata = std::nullopt},
  };
  result = chatAuth(input, identities, [&](const std::string &) { return activeExternal; });
  REQUIRE(result.hasValue());
  CHECK(result.value().secret == lazycode::util::hash::sha256("fallback").substr(0, 16));
  CHECK(result.value().headers == Headers({{"Authorization", "Bearer fallback"}, {"X-Base", "v"}}));

  // No credential and no apiKey: headers pass through without Authorization.
  result = chatAuth(ChatAuthInput{.integrationID = "openrouter", .headers = {{"X-Req", "a"}}}, identities,
                    [&](const std::string &) { return ActiveCredential{}; });
  REQUIRE(result.hasValue());
  CHECK(result.value().secret == "");
  CHECK(result.value().headers == Headers({{"X-Base", "v"}}));

  // Empty apiKey is falsy and adds no bearer.
  result = chatAuth(ChatAuthInput{.integrationID = "openrouter", .apiKey = ""}, identities,
                    [&](const std::string &) { return ActiveCredential{}; });
  REQUIRE(result.hasValue());
  CHECK(result.value().headers == Headers({{"X-Base", "v"}}));

  // Header lookup failure propagates for unnamed auth too.
  IdentityService failing{
      .token = identities.token,
      .headers = [](const std::optional<Headers> &) {
        return lazycode::Result<std::optional<Headers>, identity::Error>::err(tokenError());
      },
  };
  const auto failed = chatAuth(input, failing, [&](const std::string &) { return activeKey; });
  REQUIRE_FALSE(failed.hasValue());
  CHECK(std::holds_alternative<identity::TokenError>(failed.error()));
}
