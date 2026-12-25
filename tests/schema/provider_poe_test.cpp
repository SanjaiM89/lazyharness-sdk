#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "schema/provider_poe.hpp"

using lazycode::schema::Json;
using namespace lazycode::schema::provider_poe;

namespace {

QueryParams params(std::initializer_list<std::pair<const std::string, std::string>> items) {
  return QueryParams(items.begin(), items.end());
}

}  // namespace

TEST_CASE("Poe callback validation mirrors state, issuer, error and code checks", "[provider-poe]") {
  const std::string state = "state-1";

  // Valid callbacks without error and with a non-blank code.
  CHECK_FALSE(callbackError(params({{"state", state}, {"code", "auth-code"}}), state).has_value());
  CHECK_FALSE(callbackError(params({{"state", state}, {"code", " code "}}), state).has_value());
  // Issuer is optional, but when present must match exactly.
  CHECK_FALSE(callbackError(params({{"state", state}, {"code", "c"}, {"iss", "https://poe.com"}}), state).has_value());
  CHECK(callbackError(params({{"state", state}, {"code", "c"}, {"iss", "https://poe.com/"}}), state) ==
        std::optional<std::string>{"Invalid OAuth issuer"});
  CHECK(callbackError(params({{"state", state}, {"code", "c"}, {"iss", ""}}), state) ==
        std::optional<std::string>{"Invalid OAuth issuer"});

  // State mismatch and missing state.
  CHECK(callbackError(params({{"state", "other"}, {"code", "c"}}), state) ==
        std::optional<std::string>{"Invalid OAuth state"});
  CHECK(callbackError(params({{"code", "c"}}), state) == std::optional<std::string>{"Invalid OAuth state"});
  CHECK(callbackError(params({{"state", ""}, {"error", "access_denied"}}), "expected-state") ==
        std::optional<std::string>{"Invalid OAuth state"});

  // Error details fall back to error, then default; leaked state becomes generic.
  CHECK(callbackError(params({{"state", state}, {"error", "server_error"}}), state) ==
        std::optional<std::string>{"server_error"});
  CHECK(callbackError(params({{"state", state},
                             {"error", "access_denied"},
                             {"error_description", "User declined access"}}),
                      state) == std::optional<std::string>{"User declined access"});
  CHECK(callbackError(params({{"state", state}, {"error", "x"}, {"error_description", ""}}), state) ==
        std::optional<std::string>{"x"});
  CHECK(callbackError(params({{"state", state}, {"error", "e"}, {"error_description", "contains state-1"}}), state) ==
        std::optional<std::string>{"Poe authorization failed"});
  CHECK(callbackError(params({{"state", state}, {"error", ""}}), state) ==
        std::optional<std::string>{"Authorization denied"});
  CHECK(callbackError(params({{"state", state}}), state) ==
        std::optional<std::string>{"Missing authorization code"});
  CHECK(callbackError(params({{"state", state}, {"code", ""}}), state) ==
        std::optional<std::string>{"Missing authorization code"});
  CHECK(callbackError(params({{"state", state}, {"code", "   "}}), state) ==
        std::optional<std::string>{"Missing authorization code"});

  // Cancelled page only for access_denied with matching state and issuer.
  CHECK(cancelled(params({{"state", state}, {"error", "access_denied"}}), state));
  CHECK(cancelled(params({{"state", state}, {"error", "access_denied"}, {"iss", "https://poe.com"}}), state));
  CHECK_FALSE(cancelled(params({{"state", state}, {"error", "server_error"}}), state));
  CHECK_FALSE(cancelled(params({{"state", "other"}, {"error", "access_denied"}}), state));
  CHECK_FALSE(cancelled(params({{"state", state}, {"error", "access_denied"}, {"iss", "https://other"}}), state));
  CHECK_FALSE(cancelled(params({{"error", "access_denied"}}), state));
  CHECK_FALSE(cancelled(params({{"state", state}}), state));

  const auto queried = queryParamsFromUrl("http://127.0.0.1:1234/callback?state=a&code=b&state=ignored");
  REQUIRE(queried.has_value());
  CHECK(queried->at("state") == "a");
  CHECK(queried->at("code") == "b");
  CHECK_FALSE(queryParamsFromUrl("not a url").has_value());
}

TEST_CASE("Poe token parsing, expiry and exchange errors follow upstream rules", "[provider-poe]") {
  const auto trimmed = parseTokenText(R"({"api_key":" poe-key "})");
  REQUIRE(trimmed.has_value());
  CHECK(trimmed->apiKey == "poe-key");
  CHECK_FALSE(trimmed->apiKeyExpiresIn.has_value());

  const auto withSeconds = parseTokenText(R"({"api_key":"poe-key","api_key_expires_in":3600})");
  REQUIRE(withSeconds.has_value());
  CHECK(withSeconds->apiKeyExpiresIn == std::optional<double>{3600});
  const auto nullSeconds = parseTokenText(R"({"api_key":"poe-key","api_key_expires_in":null})");
  REQUIRE(nullSeconds.has_value());
  CHECK_FALSE(nullSeconds->apiKeyExpiresIn.has_value());
  const auto zeroSeconds = parseTokenText(R"({"api_key":"poe-key","api_key_expires_in":0})");
  REQUIRE(zeroSeconds.has_value());
  CHECK(zeroSeconds->apiKeyExpiresIn == std::optional<double>{0});
  // Integral floats are integers in JS.
  const auto floatInteger = parseTokenText(R"({"api_key":"poe-key","api_key_expires_in":1.0})");
  REQUIRE(floatInteger.has_value());
  CHECK(floatInteger->apiKeyExpiresIn == std::optional<double>{1.0});

  // Invalid token responses.
  CHECK_FALSE(parseTokenText("{}").has_value());
  CHECK_FALSE(parseTokenText("{").has_value());
  CHECK_FALSE(parseTokenText(R"({"api_key":"   "})").has_value());
  CHECK_FALSE(parseTokenText(R"({"api_key":"poe key"})").has_value());
  CHECK_FALSE(parseTokenText(R"({"api_key":5})").has_value());
  CHECK_FALSE(parseTokenText(R"({"api_key":"k","api_key_expires_in":-1})").has_value());
  CHECK_FALSE(parseTokenText(R"({"api_key":"k","api_key_expires_in":1.5})").has_value());
  CHECK_FALSE(parseTokenText(R"({"api_key":"k","api_key_expires_in":"3600"})").has_value());
  CHECK_FALSE(parseTokenText("[]").has_value());
  CHECK_FALSE(parseToken(Json{{"api_key", "k"}, {"api_key_expires_in", true}}).has_value());

  // Expiry computation.
  Token token;
  token.apiKey = "k";
  const auto noneExpiry = computeExpiry(token, 1000);
  REQUIRE(noneExpiry.hasValue());
  CHECK(noneExpiry.value() == maxExpiry);
  token.apiKeyExpiresIn = 3600.0;
  const auto expiry = computeExpiry(token, 1000);
  REQUIRE(expiry.hasValue());
  CHECK(expiry.value() == 3601000);
  token.apiKeyExpiresIn = 0.0;
  const auto immediate = computeExpiry(token, 5000);
  REQUIRE(immediate.hasValue());
  CHECK(immediate.value() == 5000);
  // Max boundary is accepted at now=0; any elapsed time exceeds maxExpiry.
  token.apiKeyExpiresIn = 8640000000000.0;
  const auto boundary = computeExpiry(token, 0);
  REQUIRE(boundary.hasValue());
  CHECK(boundary.value() == maxExpiry);
  const auto over = computeExpiry(token, 1);
  REQUIRE_FALSE(over.hasValue());
  CHECK(over.error() == "Invalid Poe API key expiry");
  token.apiKeyExpiresIn = 8639999999999.0;
  const auto below = computeExpiry(token, 0);
  REQUIRE(below.hasValue());
  CHECK(below.value() == 8639999999999000LL);
  token.apiKeyExpiresIn = 1e20;
  const auto huge = computeExpiry(token, 0);
  REQUIRE_FALSE(huge.hasValue());
  CHECK(huge.error() == "Invalid Poe API key expiry");
  token.apiKeyExpiresIn = 1.5;
  const auto fractional = computeExpiry(token, 0);
  REQUIRE_FALSE(fractional.hasValue());
  CHECK(fractional.error() == "Invalid Poe API key expiry");

  // Exchange error detail rules and secret redaction.
  CHECK(tokenExchangeError(400, R"({"error":"invalid_grant","error_description":"Code expired"})", "auth-code",
                           "verifier") == "Poe token exchange failed: Code expired");
  CHECK(tokenExchangeError(400, R"({"error":"invalid_grant"})", "code", "verifier") ==
        "Poe token exchange failed: invalid_grant");
  CHECK(tokenExchangeError(502, "Bad gateway", "code", "verifier") == "Poe token exchange failed (502)");
  CHECK(tokenExchangeError(400, R"({"error_description":"Rejected auth-code"})", "auth-code", "verifier") ==
        "Poe token exchange failed (400)");
  CHECK(tokenExchangeError(400, R"({"error_description":"bad verifier-secret"})", "code", "verifier-secret") ==
        "Poe token exchange failed (400)");
  CHECK(tokenExchangeError(400, R"({"error_description":"","error":"fallback"})", "code", "verifier") ==
        "Poe token exchange failed: fallback");
  CHECK(tokenExchangeError(400, R"({"error_description":5,"error":"fallback"})", "code", "verifier") ==
        "Poe token exchange failed: fallback");
  CHECK(tokenExchangeError(500, "[]", "code", "verifier") == "Poe token exchange failed (500)");
  CHECK(tokenExchangeError(500, "{", "code", "verifier") == "Poe token exchange failed (500)");
  // An empty code/verifier still matches inside detail, so the status form is used.
  CHECK(tokenExchangeError(400, R"({"error":"x"})", "", "v") == "Poe token exchange failed (400)");

  // Authorize URL carries the exact query parameters.
  const std::string url = authorizeUrl("http://127.0.0.1:4321/callback", "st ate", "ch+allenge");
  CHECK(url.rfind("https://poe.com/oauth/authorize?", 0) == 0);
  const auto queried = queryParamsFromUrl(url);
  REQUIRE(queried.has_value());
  CHECK(queried->at("response_type") == "code");
  CHECK(queried->at("client_id") == "client_728290227fc048cc9262091a1ea197ea");
  CHECK(queried->at("redirect_uri") == "http://127.0.0.1:4321/callback");
  CHECK(queried->at("scope") == "apikey:create");
  CHECK(queried->at("code_challenge") == "ch+allenge");
  CHECK(queried->at("code_challenge_method") == "S256");
  CHECK(queried->at("state") == "st ate");
  CHECK(url.find("st+ate") != std::string::npos);
  CHECK(url.find("ch%2Ballenge") != std::string::npos);
}
