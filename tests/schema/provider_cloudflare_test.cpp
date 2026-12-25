#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "schema/form.hpp"
#include "schema/provider_cloudflare.hpp"

using lazycode::schema::Json;
using lazycode::schema::encodeValue;
using lazycode::schema::form::Field;
using namespace lazycode::schema::provider_cloudflare;

TEST_CASE("cloudflare provider workers helpers resolve account IDs, forms and settings", "[provider-cloudflare]") {
  CHECK(stringOption(Json{{"accountId", "acct"}}, "accountId") == std::optional<std::string>{"acct"});
  CHECK(stringOption(Json{{"accountId", ""}}, "accountId") == std::optional<std::string>{""});
  CHECK_FALSE(stringOption(Json{{"accountId", 5}}, "accountId").has_value());
  CHECK_FALSE(stringOption(Json{{"accountId", nullptr}}, "accountId").has_value());
  CHECK_FALSE(stringOption(Json::array(), "accountId").has_value());

  CHECK(resolveAccountId(Json{{"accountId", "configured"}}, std::optional<std::string>{"env"}) ==
        std::optional<std::string>{"configured"});
  CHECK(resolveAccountId(Json{{"accountId", ""}}, std::optional<std::string>{"env"}) ==
        std::optional<std::string>{""});
  CHECK(resolveAccountId(Json{{"accountId", 1}}, std::optional<std::string>{"env"}) ==
        std::optional<std::string>{"env"});
  CHECK(resolveAccountId(Json::object(), std::nullopt) == std::nullopt);

  CHECK(workersEndpoint("abc123") == "https://api.cloudflare.com/client/v4/accounts/abc123/ai/v1");

  const Json accountForm = encodeValue(Field{workersAccountField()});
  CHECK(accountForm == Json{{"type", "string"},
                            {"key", "accountId"},
                            {"title", "Enter your Cloudflare Account ID"},
                            {"placeholder", "e.g. 1234567890abcdef1234567890abcdef"},
                            {"required", true}});

  CHECK_FALSE(workersForm(Json::object(), std::optional<std::string>{"env"}).has_value());
  CHECK_FALSE(workersForm(Json{{"accountId", "configured"}}, std::nullopt).has_value());
  CHECK_FALSE(workersForm(Json{{"baseURL", "https://proxy.example/v1"}}, std::nullopt).has_value());
  CHECK_FALSE(workersForm(Json{{"baseURL", ""}}, std::nullopt).has_value());
  // Empty strings are falsy for the form visibility check.
  CHECK(workersForm(Json::object(), std::optional<std::string>{""}).has_value());
  CHECK(workersForm(Json{{"accountId", ""}}, std::nullopt).has_value());
  // Non-string baseURL does not suppress the form.
  CHECK(workersForm(Json{{"baseURL", 5}}, std::nullopt).has_value());

  // The native package check is an exact string match against the full package.
  const auto nativePkg = workersSettings(Json::object(), Json::object(),
                                         "@opencode/ai/providers/cloudflare-workers-ai",
                                         std::optional<std::string>{"acct"});
  REQUIRE(nativePkg.has_value());
  CHECK(*nativePkg == Json{{"accountId", "acct"}});

  const auto derived =
      workersSettings(Json{{"timeout", 10}}, Json{{"accountId", "login-acct"}}, "aisdk:test-provider", std::nullopt);
  REQUIRE(derived.has_value());
  CHECK(*derived == Json{{"timeout", 10},
                         {"baseURL", "https://api.cloudflare.com/client/v4/accounts/login-acct/ai/v1"}});

  const auto configured =
      workersSettings(Json{{"accountId", "configured"}}, Json::object(), "aisdk:test-provider",
                      std::optional<std::string>{"env"});
  REQUIRE(configured.has_value());
  CHECK((*configured)["baseURL"] == "https://api.cloudflare.com/client/v4/accounts/configured/ai/v1");

  // Login metadata overrides configured settings when resolving the account ID.
  const auto loginWins = workersSettings(Json{{"accountId", "configured"}}, Json{{"accountId", "login"}},
                                         "aisdk:test-provider", std::nullopt);
  REQUIRE(loginWins.has_value());
  CHECK((*loginWins)["baseURL"] == "https://api.cloudflare.com/client/v4/accounts/login/ai/v1");

  // A non-string login accountId overlays and shadows the configured string.
  CHECK_FALSE(workersSettings(Json{{"accountId", "configured"}}, Json{{"accountId", 5}},
                              "aisdk:test-provider", std::nullopt)
                  .has_value());
  const auto loginEmpty = workersSettings(Json{{"accountId", "configured"}}, Json::object(), "aisdk:test-provider",
                                          std::nullopt);
  REQUIRE(loginEmpty.has_value());
  CHECK((*loginEmpty)["baseURL"] == "https://api.cloudflare.com/client/v4/accounts/configured/ai/v1");

  // Configured baseURL string leaves settings untouched.
  CHECK_FALSE(workersSettings(Json{{"baseURL", "https://proxy.example/v1"}}, Json{{"accountId", "login"}},
                              "aisdk:test-provider", std::optional<std::string>{"env"})
                  .has_value());
  CHECK_FALSE(workersSettings(Json{{"baseURL", ""}}, Json::object(), "aisdk:test-provider",
                              std::optional<std::string>{"env"})
                  .has_value());

  // Empty account ID is falsy after resolution.
  CHECK_FALSE(workersSettings(Json{{"accountId", ""}}, Json::object(), "aisdk:test-provider", std::nullopt)
                  .has_value());
  CHECK_FALSE(workersSettings(Json{{"accountId", ""}}, Json::object(), "aisdk:test-provider",
                              std::optional<std::string>{"env"})
                  .has_value());
  CHECK_FALSE(workersSettings(Json::object(), Json::object(), "aisdk:test-provider", std::nullopt).has_value());
}

TEST_CASE("cloudflare AI gateway helpers pick form fields and merge settings", "[provider-cloudflare]") {
  const Json accountField = encodeValue(Field{gatewayAccountField()});
  const Json gatewayField = encodeValue(Field{gatewayGatewayField()});
  CHECK(accountField == Json{{"type", "string"},
                             {"key", "accountId"},
                             {"title", "Enter your Cloudflare Account ID"},
                             {"placeholder", "e.g. 1234567890abcdef1234567890abcdef"},
                             {"required", true}});
  CHECK(gatewayField == Json{{"type", "string"},
                             {"key", "gatewayId"},
                             {"title", "Enter your Cloudflare AI Gateway ID"},
                             {"placeholder", "e.g. my-gateway"},
                             {"required", true}});

  const auto both = gatewayForm(Json::object(), std::nullopt, std::nullopt);
  REQUIRE(both.has_value());
  REQUIRE(both->items.size() == 2);
  CHECK(encodeValue(both->items[0]) == accountField);
  CHECK(encodeValue(both->items[1]) == gatewayField);

  CHECK_FALSE(gatewayForm(Json::object(), std::optional<std::string>{"account"},
                          std::optional<std::string>{"gateway"})
                  .has_value());
  // Empty env values are falsy and do not suppress fields.
  const auto emptyEnv = gatewayForm(Json::object(), std::optional<std::string>{""},
                                    std::optional<std::string>{""});
  REQUIRE(emptyEnv.has_value());
  CHECK(emptyEnv->items.size() == 2);

  const auto onlyGateway = gatewayForm(Json::object(), std::optional<std::string>{"account"}, std::nullopt);
  REQUIRE(onlyGateway.has_value());
  REQUIRE(onlyGateway->items.size() == 1);
  CHECK(encodeValue(onlyGateway->items[0]) == gatewayField);

  const auto onlyAccount = gatewayForm(Json::object(), std::nullopt, std::optional<std::string>{"gateway"});
  REQUIRE(onlyAccount.has_value());
  REQUIRE(onlyAccount->items.size() == 1);
  CHECK(encodeValue(onlyAccount->items[0]) == accountField);

  // Configured strings (including empty) count as provided; non-strings do not.
  CHECK_FALSE(gatewayForm(Json{{"accountId", "configured"}, {"gatewayId", ""}}, std::nullopt, std::nullopt)
                  .has_value());
  const auto configuredAccountOnly =
      gatewayForm(Json{{"accountId", "configured"}}, std::nullopt, std::nullopt);
  REQUIRE(configuredAccountOnly.has_value());
  REQUIRE(configuredAccountOnly->items.size() == 1);
  CHECK(encodeValue(configuredAccountOnly->items[0]) == gatewayField);
  const auto nonString =
      gatewayForm(Json{{"accountId", 5}, {"gatewayId", 6}}, std::nullopt, std::nullopt);
  REQUIRE(nonString.has_value());
  CHECK(nonString->items.size() == 2);
  CHECK_FALSE(gatewayForm(Json{{"baseURL", "https://proxy.example/v1"}}, std::nullopt, std::nullopt).has_value());
  CHECK_FALSE(gatewayForm(Json{{"baseURL", ""}}, std::nullopt, std::nullopt).has_value());

  // No update when environment and login give nothing.
  CHECK_FALSE(gatewaySettings(Json::object(), Json::object(), std::nullopt, std::nullopt).has_value());
  CHECK_FALSE(gatewaySettings(Json{{"timeout", 1}}, Json::object(), std::optional<std::string>{""},
                              std::optional<std::string>{""})
                  .has_value());

  const auto envOnly = gatewaySettings(Json::object(), Json::object(),
                                       std::optional<std::string>{"account"}, std::optional<std::string>{"gateway"});
  REQUIRE(envOnly.has_value());
  CHECK(*envOnly == Json{{"accountId", "account"}, {"gatewayId", "gateway"}});

  // Configured settings override environment IDs.
  const auto configured = gatewaySettings(Json{{"accountId", "configured-account"}, {"gatewayId", "configured-gateway"}},
                                          Json::object(), std::optional<std::string>{"env-account"},
                                          std::optional<std::string>{"env-gateway"});
  REQUIRE(configured.has_value());
  CHECK(*configured == Json{{"accountId", "configured-account"}, {"gatewayId", "configured-gateway"}});

  // Login metadata overrides both environment and configured settings.
  const auto login = gatewaySettings(Json{{"accountId", "configured"}, {"keep", true}},
                                     Json{{"accountId", "login-account"}, {"gatewayId", "login-gateway"}},
                                     std::optional<std::string>{"env-account"}, std::nullopt);
  REQUIRE(login.has_value());
  CHECK(*login == Json{{"accountId", "login-account"},
                       {"gatewayId", "login-gateway"},
                       {"keep", true}});

  // Login metadata alone triggers an update even without environment IDs.
  const auto loginOnly = gatewaySettings(Json{{"timeout", 5}}, Json{{"gatewayId", "form-gateway"}}, std::nullopt,
                                         std::nullopt);
  REQUIRE(loginOnly.has_value());
  CHECK(*loginOnly == Json{{"timeout", 5}, {"gatewayId", "form-gateway"}});

  // Configured baseURL string blocks all updates.
  CHECK_FALSE(gatewaySettings(Json{{"baseURL", "https://proxy.example/v1"}}, Json{{"accountId", "login"}},
                              std::optional<std::string>{"env"}, std::optional<std::string>{"gateway"})
                  .has_value());
  CHECK_FALSE(gatewaySettings(Json{{"baseURL", ""}}, Json{{"accountId", "login"}}, std::nullopt, std::nullopt)
                  .has_value());
  // Non-string baseURL does not block updates and is overwritten only if env/login supply one.
  const auto nonStringBase = gatewaySettings(Json{{"baseURL", 5}}, Json::object(),
                                             std::optional<std::string>{"env"}, std::nullopt);
  REQUIRE(nonStringBase.has_value());
  CHECK(*nonStringBase == Json{{"baseURL", 5}, {"accountId", "env"}});
}
