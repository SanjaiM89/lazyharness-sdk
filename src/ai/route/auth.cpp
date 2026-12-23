#include "ai/route/auth.hpp"

#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <string>

namespace lazycode::ai::route::auth {

namespace {

Definition makeAuth(std::function<AuthResult(const AuthInput &)> apply,
                    std::optional<std::function<Definition(const Credential &)>> override = std::nullopt) {
  Definition self;
  self.apply = std::move(apply);
  self.withKey = std::move(override);
  // The closures below outlive this call, so they capture copies made before
  // the members were moved into `self`.
  const auto base = self.apply;
  const auto ownKey = self.withKey;

  self.chain = [base, ownKey](const Definition &that) -> Definition {
    std::optional<std::function<Definition(const Credential &)>> next;
    if (that.withKey) {
      const auto rightKey = that.withKey;
      next = [base, rightKey](const Credential &credential) {
        return makeAuth(base).andThen((*rightKey)(credential));
      };
    } else if (ownKey) {
      next = [ownKey, that](const Credential &credential) {
        return (*ownKey)(credential).andThen(that);
      };
    }
    return makeAuth(
        [base, that](const AuthInput &input) -> AuthResult {
          auto headers = base(input);
          if (!headers) return headers;
          AuthInput forwarded = input;
          forwarded.headers = headers.value();
          return that.apply(forwarded);
        },
        next);
  };

  self.otherwise = [base, ownKey](const Definition &that) -> Definition {
    return makeAuth(
        [base, that](const AuthInput &input) -> AuthResult {
          auto result = base(input);
          if (result) return result;
          if (result.error().kind != AuthFailure::Kind::missingCredential) return result;
          return that.apply(input);
        },
        ownKey ? ownKey : that.withKey);
  };
  return self;
}

Credential credentialInput(const ApiKeyInput &source) { return optional(source, "value"); }
Credential credentialInput(const Credential &source) { return source; }

}  // namespace

MissingCredentialError::MissingCredentialError(std::string source, std::optional<std::string> message)
    : std::runtime_error(message.value_or("Missing auth credential: " + source)), source_(std::move(source)) {}

AuthFailure AuthFailure::missing(std::string message) { return AuthFailure{Kind::missingCredential, std::move(message), std::nullopt}; }

AuthFailure AuthFailure::config(std::string message) { return AuthFailure{Kind::config, std::move(message), std::nullopt}; }

Credential credential(std::function<CredentialResult()> load) { return Credential{std::move(load)}; }

Credential Credential::orElse(const Credential &that) const {
  return credential([load = load, other = that.load]() -> CredentialResult {
    auto loaded = load();
    if (loaded) return loaded;
    if (loaded.error().kind != AuthFailure::Kind::missingCredential) return loaded;
    return other();
  });
}

Definition Credential::bearer() const {
  return fromCredential(*this, [](const std::string &secret) {
    return std::map<std::string, std::string>{{"authorization", "Bearer " + secret}};
  });
}

Definition Credential::header(const std::string &name) const {
  return fromCredential(*this, [name](const std::string &secret) {
    return std::map<std::string, std::string>{{name, secret}};
  });
}

Definition Definition::andThen(const Definition &that) const {
  if (!chain) throw std::logic_error("Definition has no chain; make it with the auth constructors");
  return chain(that);
}

Definition Definition::orElse(const Definition &that) const {
  if (!otherwise) throw std::logic_error("Definition has no fallback; make it with the auth constructors");
  return otherwise(that);
}

Definition fromCredential(const Credential &source,
                          std::function<std::map<std::string, std::string>(const std::string &)> render) {
  return makeAuth([source, render = std::move(render)](const AuthInput &input) -> AuthResult {
    auto loaded = source.load();
    if (!loaded) return AuthResult::err(loaded.error());
    Headers headers = input.headers;
    headers.setAll(Headers(render(Secret::value(loaded.value()))));
    return AuthResult::ok(std::move(headers));
  });
}

Credential optional(const std::optional<ApiKeyInput> &key, const std::string &source) {
  if (!key) return credential([source]() { return CredentialResult::err(AuthFailure::missing("Missing auth credential: " + source)); });
  return credential([key = *key, source]() -> CredentialResult {
    const Secret secret = std::holds_alternative<std::string>(key) ? Secret::make(std::get<std::string>(key))
                                                                   : std::get<Secret>(key);
    if (Secret::value(secret).empty()) return CredentialResult::err(AuthFailure::missing("Missing auth credential: " + source));
    if (Secret::isPlaceholder(secret)) {
      return CredentialResult::err(
          AuthFailure::missing("The API key is the \"<redacted>\" placeholder a printed key leaves"));
    }
    return CredentialResult::ok(secret);
  });
}

Credential config(const std::string &name) {
  return credential([name]() -> CredentialResult {
    const char *value = std::getenv(name.c_str());
    if (value != nullptr && *value != '\0') return CredentialResult::ok(Secret::make(value));
    return CredentialResult::err(AuthFailure::missing(name + " is not set"));
  });
}

Credential effect(std::function<CredentialResult()> load) { return credential(std::move(load)); }

Definition none() {
  return makeAuth([](const AuthInput &input) { return AuthResult::ok(input.headers); });
}

Definition remove(const std::string &name) {
  return makeAuth([name](const AuthInput &input) {
    Headers headers = input.headers;
    headers.remove(name);
    return AuthResult::ok(std::move(headers));
  });
}

Definition custom(std::function<AuthResult(const AuthInput &)> apply) { return makeAuth(std::move(apply)); }

Definition withKey(Definition definition, std::function<Definition(const Credential &)> override) {
  return makeAuth(definition.apply, std::move(override));
}

Definition bearer(const ApiKeyInput &source) { return credentialInput(source).bearer(); }
Definition bearer(const Credential &source) { return credentialInput(source).bearer(); }

Definition header(const std::string &name, const ApiKeyInput &source) { return credentialInput(source).header(name); }
Definition header(const std::string &name, const Credential &source) { return credentialInput(source).header(name); }

HeaderFor header(const std::string &name) { return HeaderFor{name}; }

bool isApiKey(const Authentication &auth) { return std::holds_alternative<ApiKey>(auth); }

ApiKey apiKey(const std::vector<std::string> &env, std::optional<std::string> header,
              std::optional<std::string> prefix, std::optional<bool> authToken) {
  ApiKey out;
  out.env = env;
  out.header = header.value_or("authorization");
  std::string lowered = out.header;
  for (auto &c : lowered) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  out.prefix = prefix.value_or(lowered == "authorization" ? "Bearer " : "");
  out.authToken = authToken;
  return out;
}

Credential apiKeyCredential(const std::vector<std::string> &env, const std::optional<ApiKeyInput> &key) {
  Credential loaded = optional(key, "apiKey");
  for (const auto &name : env) loaded = loaded.orElse(config(name));
  return loaded;
}

Definition fromApiKey(const ApiKey &format, const Credential &credential) {
  return fromCredential(credential, [format](const std::string &secret) {
    return std::map<std::string, std::string>{{format.header, format.prefix + secret}};
  });
}

Definition fromAuthentication(const std::optional<Authentication> &auth, const std::optional<ApiKeyInput> &key) {
  if (!auth) return none();
  if (const auto *definition = std::get_if<Definition>(&*auth)) return *definition;
  const ApiKey &format = std::get<ApiKey>(*auth);
  const auto render = [format](const Credential &credential) { return fromApiKey(format, credential); };
  return withKey(render(apiKeyCredential(format.env, key)), render);
}

Definition fromAuthenticationWithoutKey(const std::optional<Authentication> &auth) {
  if (!auth) return none();
  if (const auto *definition = std::get_if<Definition>(&*auth)) return *definition;
  const ApiKey &format = std::get<ApiKey>(*auth);
  const auto render = [format](const Credential &credential) { return fromApiKey(format, credential); };
  return withKey(none(), render);
}

schema::AIError toAIError(const AuthFailure &failure) {
  if (failure.aiError) return *failure.aiError;
  schema::Authentication reason;
  reason.message = failure.kind == AuthFailure::Kind::missingCredential
                       ? failure.message
                       : "Failed to resolve auth config: " + failure.message;
  return schema::AIError{reason, std::nullopt};
}

std::function<lazycode::Result<Headers, schema::AIError>(const AuthInput &)> toEffect(const Definition &input) {
  return [input](const AuthInput &authInput) -> lazycode::Result<Headers, schema::AIError> {
    auto result = input.apply(authInput);
    if (!result) return lazycode::Result<Headers, schema::AIError>::err(toAIError(result.error()));
    return lazycode::Result<Headers, schema::AIError>::ok(std::move(result.value()));
  };
}

}  // namespace lazycode::ai::route::auth
