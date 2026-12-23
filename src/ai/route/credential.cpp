#include "ai/route/credential.hpp"

#include <string>

namespace lazycode::ai::route::credential {

namespace {

std::optional<auth::Credential> apiKeyCredential(const auth_source::Source &source,
                                                const std::optional<ApiKeyInput> &key) {
  if (key) return auth::apiKeyCredential({}, key);
  if (source.type == auth_source::Source::Type::key) return auth::apiKeyCredential({}, source.key);
  if (source.type == auth_source::Source::Type::env) return auth::apiKeyCredential(source.vars);
  return std::nullopt;
}

auth::Definition failing(const std::string &message) {
  return auth::custom([message](const auth::AuthInput &) -> auth::AuthResult {
    schema::Authentication reason;
    reason.message = message;
    auth::AuthFailure failure = auth::AuthFailure::missing(message);
    failure.aiError = schema::AIError{reason, std::nullopt};
    return auth::AuthResult::err(std::move(failure));
  });
}

}  // namespace

auth::Definition resolve(const std::optional<auth::Authentication> &api, const auth_source::Source &source,
                         const std::optional<ApiKeyInput> &key) {
  const auto loaded = apiKeyCredential(source, key);
  if (loaded) {
    if (api && !auth::isApiKey(*api)) {
      const auto &definition = std::get<auth::Definition>(*api);
      if (definition.withKey) return (*definition.withKey)(*loaded);
    }
    const auth::ApiKey format =
        api && auth::isApiKey(*api) ? std::get<auth::ApiKey>(*api) : auth::apiKey({});
    return auth::fromApiKey(format, *loaded);
  }
  if (source.type == auth_source::Source::Type::custom) {
    if (auto handler = auth_source::handlerOf(source)) return *handler;
    return failing("A custom auth source needs the handler its provider made");
  }
  return auth::none();
}

lazycode::Result<std::optional<std::string>, schema::AIError> resolveApiKey(
    const auth_source::Source &source, const std::optional<ApiKeyInput> &key) {
  using Outcome = lazycode::Result<std::optional<std::string>, schema::AIError>;
  const auto loaded = apiKeyCredential(source, key);
  if (!loaded) return Outcome::ok(std::nullopt);
  const auto value = loaded->load();
  if (!value) {
    // A model with no key configured simply has none; an explicit key's
    // failure is a real error.
    if (!key && source.type == auth_source::Source::Type::env &&
        value.error().kind == auth::AuthFailure::Kind::missingCredential) {
      return Outcome::ok(std::nullopt);
    }
    return Outcome::err(auth::toAIError(value.error()));
  }
  return Outcome::ok(std::optional<std::string>(Secret::value(value.value())));
}

}  // namespace lazycode::ai::route::credential
