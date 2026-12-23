#pragma once

#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ai/headers.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "ai/secret.hpp"
#include "util/result.hpp"

namespace lazycode::ai::route::auth {

// A credential source that is not configured.
class MissingCredentialError : public std::runtime_error {
 public:
  static constexpr std::string_view tag = "MissingCredentialError";

  explicit MissingCredentialError(std::string source, std::optional<std::string> message = std::nullopt);

  [[nodiscard]] const std::string &source() const { return source_; }

 private:
  std::string source_;
};

// Effect's Config error, reduced to its message.
struct ConfigError {
  std::string message;
};

// One failure channel for credentials and auth definitions.
struct AuthFailure {
  enum class Kind { missingCredential, config };

  Kind kind = Kind::missingCredential;
  std::string message;
  std::optional<schema::AIError> aiError;

  static AuthFailure missing(std::string message);
  static AuthFailure config(std::string message);
};

using CredentialResult = lazycode::Result<Secret, AuthFailure>;
using AuthResult = lazycode::Result<Headers, AuthFailure>;

struct AuthInput {
  std::optional<schema::HttpOptions> http;
  std::string method = "POST";
  std::string url;
  std::string body;
  Headers headers;
};

struct Definition;

// A source of one secret.
struct Credential {
  std::function<CredentialResult()> load;

  Credential orElse(const Credential &that) const;
  Definition bearer() const;
  Definition header(const std::string &name) const;
};

// How a request is authorized: headers in, headers out.
struct Definition {
  std::function<AuthResult(const AuthInput &)> apply;
  std::optional<std::function<Definition(const Credential &)>> withKey;
  // Set by the factory behind andThen/orElse.
  std::function<Definition(const Definition &)> chain;
  std::function<Definition(const Definition &)> otherwise;

  Definition andThen(const Definition &that) const;
  Definition orElse(const Definition &that) const;
};

template <class A>
A pipe(const Credential &self, const std::function<A(const Credential &)> &next) {
  return next(self);
}

template <class A>
A pipe(const Definition &self, const std::function<A(const Definition &)> &next) {
  return next(self);
}

Credential credential(std::function<CredentialResult()> load);

// The definition that renders `source` with `render`.
Definition fromCredential(const Credential &source, std::function<std::map<std::string, std::string>(const std::string &)> render);

// A credential for an explicit key, failing with a missing-credential error.
Credential optional(const std::optional<ApiKeyInput> &key, const std::string &source = "optional value");

// A credential read from the environment variable `name` when a request is sent.
Credential config(const std::string &name);

// A credential from an already-effectful load.
Credential effect(std::function<CredentialResult()> load);

Definition none();
Definition remove(const std::string &name);
Definition custom(std::function<AuthResult(const AuthInput &)> apply);
Definition withKey(Definition definition, std::function<Definition(const Credential &)> override);

// `Authorization: Bearer` by default; header() sets another header.
Definition bearer(const ApiKeyInput &source);
Definition bearer(const Credential &source);
Definition header(const std::string &name, const ApiKeyInput &source);
Definition header(const std::string &name, const Credential &source);

// The curried header: `header(name)(source)` takes a key or a loaded credential.
struct HeaderFor {
  std::string name;

  Definition operator()(const ApiKeyInput &source) const { return header(name, source); }
  Definition operator()(const Credential &source) const { return header(name, source); }
};
HeaderFor header(const std::string &name);

// API key authentication as plain data.
struct ApiKey {
  std::vector<std::string> env;
  std::string header = "authorization";
  std::string prefix;
  std::optional<bool> authToken;
};

// A provider's authentication: API key data, or a definition for anything
// else (signing, OAuth, ...).
using Authentication = std::variant<ApiKey, Definition>;

bool isApiKey(const Authentication &auth);

ApiKey apiKey(const std::vector<std::string> &env, std::optional<std::string> header = std::nullopt,
              std::optional<std::string> prefix = std::nullopt, std::optional<bool> authToken = std::nullopt);

// Loads an API key: an explicit key, else the first set variable in `env`.
Credential apiKeyCredential(const std::vector<std::string> &env, const std::optional<ApiKeyInput> &key = std::nullopt);

Definition fromApiKey(const ApiKey &format, const Credential &credential);

// `false` for the key in upstream is `withoutKey`.
Definition fromAuthentication(const std::optional<Authentication> &auth,
                              const std::optional<ApiKeyInput> &key = std::nullopt);
Definition fromAuthenticationWithoutKey(const std::optional<Authentication> &auth);

schema::AIError toAIError(const AuthFailure &failure);

// Apply a definition, mapping failures to AIError.
std::function<lazycode::Result<Headers, schema::AIError>(const AuthInput &)> toEffect(const Definition &input);

}  // namespace lazycode::ai::route::auth
