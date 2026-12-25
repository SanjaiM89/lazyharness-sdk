#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "schema/identity.hpp"
#include "util/base64.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::identity;

namespace {

config::Document makeDocument(config::Info info) { return config::Document{std::nullopt, std::move(info)}; }

std::string jwtFromPayload(const std::string &payload) {
  const std::vector<uint8_t> bytes(payload.begin(), payload.end());
  return "header." + lazycode::util::bytesToBase64Url(bytes) + ".signature";
}

}  // namespace

TEST_CASE("Identity errors format messages and round trip tagged codecs", "[identity]") {
  CHECK(identity::METHOD == "oidc");
  CHECK(integrationID("acme") == "identity:acme");

  const NotFoundError notFound{"missing"};
  CHECK(notFound.message() == "Identity \"missing\" isn't defined. Add it to \"identities\" in your config.");

  const SignInRequiredError noReason{"acme", "Acme SSO", std::nullopt};
  CHECK(noReason.message() == "Sign in to Acme SSO in /connect.");
  const SignInRequiredError emptyReason{"acme", "Acme SSO", std::string{}};
  CHECK(emptyReason.message() == "Sign in to Acme SSO in /connect.");
  const SignInRequiredError reason{"acme", "Acme SSO", "The sign-in expired"};
  CHECK(reason.message() == "The sign-in expired. Sign in to Acme SSO in /connect.");

  const TokenError tokenError{"acme", "Acme SSO", "the command printed no token"};
  CHECK(tokenError.message() == "Could not get a token for Acme SSO: the command printed no token");

  const Json encodedNotFound = encode(notFound);
  CHECK(encodedNotFound == Json{{"_tag", "Identity.NotFound"}, {"identity", "missing"}});
  CHECK(decode<NotFoundError>(encodedNotFound).value() == notFound);

  const Json encodedSignIn = encode(reason);
  CHECK(encodedSignIn ==
        Json{{"_tag", "Identity.SignInRequired"},
             {"identity", "acme"},
             {"name", "Acme SSO"},
             {"reason", "The sign-in expired"}});
  CHECK(decode<SignInRequiredError>(encodedSignIn).value() == reason);
  const Json encodedNoReason = encode(noReason);
  CHECK_FALSE(encodedNoReason.contains("reason"));
  CHECK(decode<SignInRequiredError>(encodedNoReason).value() == noReason);

  const Json encodedToken = encode(tokenError);
  CHECK(decode<TokenError>(encodedToken).value() == tokenError);

  REQUIRE_FALSE(decode<NotFoundError>(Json{{"_tag", "Identity.Token"}, {"identity", "x"}}).hasValue());
  REQUIRE_FALSE(decode<NotFoundError>(Json{{"_tag", "Identity.NotFound"}}).hasValue());
  REQUIRE_FALSE(decode<SignInRequiredError>(
                   Json{{"_tag", "Identity.SignInRequired"}, {"identity", "a"}, {"name", "A"}, {"reason", nullptr}})
                   .hasValue());
  REQUIRE_FALSE(decode<TokenError>(Json{{"_tag", "Identity.Token"}, {"identity", "a"}, {"name", "A"}}).hasValue());
}

TEST_CASE("Identity configured merges document identities with later documents winning", "[identity]") {
  config::Info first;
  first.identities = std::map<std::string, config::identity::Info>{
      {"acme", config::identity::Oidc{"Acme SSO", "https://idp.test", "opencode", std::nullopt, std::nullopt,
                                      std::nullopt, std::nullopt, std::nullopt}},
      {"vault", config::identity::Command{"Vault", {"vault", "token"}}},
  };
  config::Info second;
  second.identities = std::map<std::string, config::identity::Info>{
      {"acme", config::identity::Command{"Acme Command", {"acme", "token"}}},
  };

  std::vector<config::Entry> entries;
  entries.push_back(config::Directory{"/tmp/project"});
  entries.push_back(makeDocument(first));
  entries.push_back(makeDocument(second));

  const Identities merged = configured(entries);
  REQUIRE(merged.size() == 2);
  REQUIRE(merged.contains("vault"));
  REQUIRE(merged.contains("acme"));
  const auto *acme = std::get_if<config::identity::Command>(&merged.at("acme"));
  REQUIRE(acme != nullptr);
  CHECK(acme->name == "Acme Command");
  const auto *vault = std::get_if<config::identity::Command>(&merged.at("vault"));
  REQUIRE(vault != nullptr);
  CHECK(vault->command == std::vector<std::string>{"vault", "token"});

  // Documents without identities contribute nothing; a later document does not drop other identities.
  CHECK(configured({}).empty());
  CHECK(configured({config::Entry{config::Directory{"/tmp/other"}}}).empty());
}

TEST_CASE("Identity header helpers find placeholders and send bearer tokens", "[identity]") {
  const Headers headers{
      {"x-portkey-api-key", "{identity:vault}"},
      {"other", "Bearer {identity:vault} and {identity:second}"},
      {"plain", "x"},
  };
  const std::set<std::string> ids = referenced(headers);
  CHECK(ids == std::set<std::string>{"second", "vault"});
  CHECK(referenced(std::optional<Headers>{}).empty());

  // Empty groups, unterminated placeholders and duplicate references.
  const Headers edge{
      {"empty", "a {identity:} b"},
      {"open", "{identity:unterminated"},
      {"repeat", "{identity:a}{identity:a}"},
      {"newline", "{identity:line\nbreak}"},
  };
  CHECK(referenced(edge) == std::set<std::string>{"a", "line\nbreak"});

  const Headers sent = bearer(Headers{{"authorization", "Bearer old"}, {"AUTHORIZATION", "Other"}, {"accept", "json"}},
                              "t1");
  CHECK(sent == Headers{{"accept", "json"}, {"Authorization", "Bearer t1"}});
  CHECK(bearer(std::optional<Headers>{}, "t2") == Headers{{"Authorization", "Bearer t2"}});

  // A header value that already carries the identity's token is sent as filled.
  const Headers filled{{"x-portkey-api-key", "t1"}, {"other", "Bearer t1 and t2"}, {"plain", "x"}};
  const auto referencedIdentity =
      requestHeaders(RequestHeadersInput{"vault", "t1", headers, filled});
  REQUIRE(referencedIdentity.has_value());
  CHECK(*referencedIdentity == filled);
  const auto notReferenced =
      requestHeaders(RequestHeadersInput{"missing", "t3", headers, filled});
  REQUIRE(notReferenced.has_value());
  CHECK(notReferenced->at("Authorization") == "Bearer t3");
  CHECK(notReferenced->at("x-portkey-api-key") == "t1");
  CHECK_FALSE(requestHeaders(RequestHeadersInput{"vault", "t1", headers, std::nullopt}).has_value());
  const auto noHeaders = requestHeaders(RequestHeadersInput{"vault", "t4", std::nullopt, std::nullopt});
  REQUIRE(noHeaders.has_value());
  CHECK(*noHeaders == Headers{{"Authorization", "Bearer t4"}});
}

TEST_CASE("Identity owns credentials only for matching oidc method issuer and client", "[identity]") {
  const config::identity::Oidc identity{"Acme SSO", "https://idp.test/realms/acme/", "opencode",
                                        std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt};

  auto credential = [](std::string methodID, std::optional<credential::Metadata> metadata) {
    return credential::OAuth{std::move(methodID), "refresh", "access", 1, std::move(metadata)};
  };

  CHECK(owns(identity, credential("oidc", credential::Metadata{{"issuer", "https://idp.test/realms/acme"},
                                                               {"client_id", "opencode"}})));
  CHECK(owns(identity, credential("oidc", credential::Metadata{{"issuer", "https://idp.test/realms/acme///"},
                                                               {"client_id", "opencode"}})));
  CHECK_FALSE(owns(identity, credential("key", credential::Metadata{{"issuer", "https://idp.test/realms/acme"},
                                                                    {"client_id", "opencode"}})));
  CHECK_FALSE(owns(identity, credential("oidc", std::nullopt)));
  CHECK_FALSE(owns(identity, credential("oidc", credential::Metadata{{"client_id", "opencode"}})));
  CHECK_FALSE(owns(identity, credential("oidc", credential::Metadata{{"issuer", 5}, {"client_id", "opencode"}})));
  CHECK_FALSE(owns(identity, credential("oidc", credential::Metadata{{"issuer", "https://elsewhere.test"},
                                                                    {"client_id", "opencode"}})));
  CHECK_FALSE(owns(identity, credential("oidc", credential::Metadata{{"issuer", "https://idp.test/realms/acme"},
                                                                    {"client_id", "someone-else"}})));
  CHECK_FALSE(owns(identity, credential("oidc", credential::Metadata{{"issuer", "https://idp.test/realms/acme"}})));
  CHECK_FALSE(
      owns(identity, credential("oidc", credential::Metadata{{"issuer", "https://idp.test/realms/acme"},
                                                             {"client_id", 1}})));
}

TEST_CASE("Identity claims decode lenient base64url payloads and expiry", "[identity]") {
  const std::string token =
      jwtFromPayload(R"({"sub":"user","exp":1700000000,"email":"a@b.test","preferred_username":"ann","name":"Ann"})");
  const auto decoded = claims(token);
  REQUIRE(decoded.has_value());
  CHECK(decoded->exp == 1700000000.0);
  CHECK(decoded->email == "a@b.test");
  CHECK(decoded->preferred_username == "ann");
  CHECK(decoded->name == "Ann");
  REQUIRE(expiry(token).has_value());
  CHECK(*expiry(token) == 1700000000000.0);

  // Missing optional claims are fine; no exp means no expiry.
  const std::string sparse = jwtFromPayload(R"({"sub":"user"})");
  const auto sparseClaims = claims(sparse);
  REQUIRE(sparseClaims.has_value());
  CHECK_FALSE(sparseClaims->exp.has_value());
  CHECK_FALSE(sparseClaims->email.has_value());
  CHECK_FALSE(expiry(sparse).has_value());

  // Padding, whitespace, non-alphabet characters and the standard base64 alphabet decode like Node.
  const std::string payload = R"({"exp":10})";
  const std::string encoded = lazycode::util::bytesToBase64Url(std::vector<uint8_t>(payload.begin(), payload.end()));
  CHECK(claims("h." + encoded + "==")->exp == 10.0);
  CHECK(claims("h." + encoded.substr(0, 2) + " " + encoded.substr(2) + "!").has_value());

  // Invalid JWTs, payloads and claim shapes.
  CHECK_FALSE(claims("not-a-jwt").has_value());
  CHECK_FALSE(claims("only.two").has_value());
  CHECK_FALSE(claims("h." + lazycode::util::bytesToBase64Url(std::vector<uint8_t>{'[', ']'})).has_value());
  CHECK_FALSE(claims(jwtFromPayload(R"({"exp":"100"})")).has_value());
  CHECK_FALSE(claims(jwtFromPayload(R"({"exp":null})")).has_value());
  CHECK_FALSE(claims(jwtFromPayload(R"({"email":5})")).has_value());
  CHECK_FALSE(claims(jwtFromPayload(R"({"email":null})")).has_value());
  CHECK_FALSE(claims(jwtFromPayload(R"({"name":true})")).has_value());
  CHECK_FALSE(expiry("nope").has_value());
}

TEST_CASE("Identity providers maps configured provider identities except filtered documents", "[identity]") {
  auto provider = [](std::optional<std::string> name, std::optional<std::string> identity) {
    config::provider::Info info;
    info.name = name;
    info.identity = identity;
    return info;
  };

  config::Info first;
  first.providers = std::map<std::string, config::provider::Info>{
      {"acme-ai", provider("Acme AI", "acme")},
      {"empty", provider("Empty", "")},
      {"plain", provider("Plain", std::nullopt)},
  };
  config::Info second;
  second.providers = std::map<std::string, config::provider::Info>{
      {"acme-ai", provider(std::nullopt, "other")},
      {"second", provider("Second", "vault")},
  };

  std::vector<config::Entry> entries;
  entries.push_back(config::Directory{"/tmp/project"});
  entries.push_back(makeDocument(first));
  entries.push_back(makeDocument(second));

  const ProviderMap mapped = providers(entries);
  REQUIRE(mapped.size() == 2);
  CHECK_FALSE(mapped.contains("empty"));
  CHECK_FALSE(mapped.contains("plain"));
  CHECK(mapped.at("acme-ai") == ProviderRef{"other", std::nullopt});
  CHECK(mapped.at("second") == ProviderRef{"vault", "Second"});

  // Callers pass a filter for integration-delivered documents; those are skipped.
  const ProviderMap localOnly = providers(entries, [&](const config::Document &document) {
    return document == makeDocument(second);
  });
  REQUIRE(localOnly.size() == 1);
  CHECK(localOnly.at("acme-ai") == ProviderRef{"acme", "Acme AI"});
  CHECK_FALSE(localOnly.contains("second"));
  CHECK(providers({}).empty());
}

TEST_CASE("Identity command output parses bare and JSON tokens with expiry", "[identity]") {
  const auto bare = parseOutput("  bare-token\n");
  REQUIRE(bare.has_value());
  CHECK(bare->token == "bare-token");
  CHECK_FALSE(bare->expires.has_value());

  CHECK_FALSE(parseOutput("").has_value());
  CHECK_FALSE(parseOutput(" \t\n").has_value());

  // Values that do not start with an object brace are bare tokens, including JSON arrays.
  const auto array = parseOutput("[1,2]");
  REQUIRE(array.has_value());
  CHECK(array->token == "[1,2]");

  const auto json = parseOutput(R"( {"token":"json-token","expires_at":1700000000} )");
  REQUIRE(json.has_value());
  CHECK(json->token == "json-token");
  REQUIRE(json->expires.has_value());
  CHECK(*json->expires == 1700000000000.0);

  const auto iso = parseOutput(R"({"token":"due-token","expires_at":"2020-01-01T00:00:00Z"})");
  REQUIRE(iso.has_value());
  REQUIRE(iso->expires.has_value());
  CHECK(*iso->expires == 1577836800000.0);

  const auto noExpiry = parseOutput(R"({"token":"t"})");
  REQUIRE(noExpiry.has_value());
  CHECK(noExpiry->token == "t");
  CHECK_FALSE(noExpiry->expires.has_value());

  // Unreadable expiries come back as NaN.
  for (const std::string payload : {
           R"({"token":"t","expires_at":"soon"})",
           R"({"token":"t","expires_at":true})",
           R"({"token":"t","expires_at":null})",
           R"({"token":"t","expires_at":[]})",
           R"({"token":"t","expires_at":{}})",
       }) {
    const auto parsed = parseOutput(payload);
    REQUIRE(parsed.has_value());
    CHECK(parsed->token == "t");
    REQUIRE(parsed->expires.has_value());
    CHECK(std::isnan(*parsed->expires));
  }

  // Objects without a usable token and invalid JSON objects are rejected.
  CHECK_FALSE(parseOutput(R"({"token":""})").has_value());
  CHECK_FALSE(parseOutput(R"({"token":5})").has_value());
  CHECK_FALSE(parseOutput(R"({"expires_at":1})").has_value());
  CHECK_FALSE(parseOutput(R"({"token":"t")").has_value());
}
