#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/config.hpp"
#include "schema/config/identity.hpp"
#include "schema/credential.hpp"

namespace lazycode::schema::identity {

// The method ID an `oidc` identity's credentials carry; see owns.
inline constexpr std::string_view METHOD = "oidc";

// The integration that holds an identity's credentials. It has a namespace of
// its own, so an identity named like a provider or MCP integration never
// reads or replaces that integration's credentials.
std::string integrationID(const std::string &id);

struct NotFoundError {
  static constexpr std::string_view type = "Identity.NotFound";

  std::string identity;

  std::string message() const;

  bool operator==(const NotFoundError &) const = default;
};

struct SignInRequiredError {
  static constexpr std::string_view type = "Identity.SignInRequired";

  std::string identity;
  std::string name;
  std::optional<std::string> reason;

  std::string message() const;

  bool operator==(const SignInRequiredError &) const = default;
};

struct TokenError {
  static constexpr std::string_view type = "Identity.Token";

  std::string identity;
  std::string name;
  std::string detail;

  std::string message() const;

  bool operator==(const TokenError &) const = default;
};

using Error = std::variant<NotFoundError, SignInRequiredError, TokenError>;

using Headers = std::map<std::string, std::string>;

// Identities from every config document, a later document replacing an
// earlier one's identity of the same ID.
using Identities = std::map<std::string, config::identity::Info>;
Identities configured(const std::vector<config::Entry> &entries);

// The identities header values reference as `{identity:<id>}`.
std::set<std::string> referenced(const Headers &headers);
std::set<std::string> referenced(const std::optional<Headers> &headers);

// Sends `token` as the bearer token, replacing any `Authorization` header in
// `headers`.
Headers bearer(const Headers &headers, const std::string &token);
Headers bearer(const std::optional<Headers> &headers, const std::string &token);

struct RequestHeadersInput {
  std::string identity;
  std::string token;
  std::optional<Headers> headers;
  std::optional<Headers> filled;
};

// What a request to a provider that names `identity` sends: `filled`, its
// `headers` with each `{identity:<id>}` filled in, and the identity's `token`
// as the bearer token unless one of those headers already carries it.
std::optional<Headers> requestHeaders(const RequestHeadersInput &input);

// Whether a credential is a sign-in for this identity: made by its OAuth
// method for the same issuer and client. A credential another definition of
// the same ID left behind is never sent, nor its refresh token used.
bool owns(const config::identity::Oidc &identity, const credential::OAuth &credential);

struct Claims {
  std::optional<double> exp;
  std::optional<std::string> email;
  std::optional<std::string> preferred_username;
  std::optional<std::string> name;

  bool operator==(const Claims &) const = default;
};

// Decodes and validates the unverified payload of a JWT. Nothing for a token
// that is not a JWT or whose claims do not match the expected shapes.
std::optional<Claims> claims(std::string_view jwt);

// The `exp` claim of a JWT in milliseconds, or nothing for a token that isn't
// a JWT or has none. Not verified.
std::optional<double> expiry(std::string_view jwt);

struct ProviderRef {
  std::string identity;
  std::optional<std::string> name;

  bool operator==(const ProviderRef &) const = default;
};

using ProviderMap = std::map<std::string, ProviderRef>;
using DocumentFilter = std::function<bool(const config::Document &)>;

// The providers config names an identity for, with the name config gives
// each; later documents win. `isIntegrationDocument` lets callers exclude
// integration-delivered documents, which upstream recognizes by their class.
ProviderMap providers(const std::vector<config::Entry> &entries,
                      const DocumentFilter &isIntegrationDocument = {});

struct CommandOutput {
  std::string token;
  // Epoch milliseconds, or NaN when `expires_at` is unreadable.
  std::optional<double> expires;

  bool operator==(const CommandOutput &) const = default;
};

// Parses a command identity's stdout: a bare token, or JSON with `token` and
// an optional `expires_at` in ISO 8601 or Unix seconds. An `expires_at` that
// is neither comes back as NaN.
std::optional<CommandOutput> parseOutput(std::string_view stdout);

}  // namespace lazycode::schema::identity

namespace lazycode::schema {

template <>
struct Codec<identity::NotFoundError> {
  static identity::NotFoundError decode(const Json &value);
  static Json encode(const identity::NotFoundError &value);
};

template <>
struct Codec<identity::SignInRequiredError> {
  static identity::SignInRequiredError decode(const Json &value);
  static Json encode(const identity::SignInRequiredError &value);
};

template <>
struct Codec<identity::TokenError> {
  static identity::TokenError decode(const Json &value);
  static Json encode(const identity::TokenError &value);
};

}  // namespace lazycode::schema
