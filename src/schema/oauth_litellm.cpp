#include "schema/oauth_litellm.hpp"

#include <utility>

#include "util/gateway_url.hpp"

namespace lazycode::schema::oauth_litellm {
namespace {

bool requiredString(const Json &object, const char *key, std::string &out) {
  const auto found = object.find(key);
  if (found == object.end() || !found->is_string()) return false;
  out = found->get<std::string>();
  return true;
}

bool optionalString(const Json &object, const char *key, std::optional<std::string> &out) {
  const auto found = object.find(key);
  if (found == object.end()) return true;
  if (!found->is_string()) return false;
  out = found->get<std::string>();
  return true;
}

std::optional<SignIn> decodeObject(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  SignIn out;
  if (!requiredString(value, "baseURL", out.baseURL)) return std::nullopt;
  if (!requiredString(value, "clientID", out.clientID)) return std::nullopt;
  if (!requiredString(value, "tokenEndpoint", out.tokenEndpoint)) return std::nullopt;
  if (!requiredString(value, "revocationEndpoint", out.revocationEndpoint)) return std::nullopt;
  if (!requiredString(value, "resource", out.resource)) return std::nullopt;
  if (!optionalString(value, "userID", out.userID)) return std::nullopt;
  if (!optionalString(value, "teamID", out.teamID)) return std::nullopt;
  if (!optionalString(value, "teamName", out.teamName)) return std::nullopt;
  return out;
}

}  // namespace

std::optional<SignIn> decodeSignIn(const Json &value) { return decodeObject(value); }

std::optional<SignIn> decodeSignIn(const credential::Metadata &metadata) {
  Json object = Json::object();
  for (const auto &[key, value] : metadata) object[key] = value;
  return decodeObject(object);
}

std::optional<SignIn> decodeSignIn(const std::optional<credential::Metadata> &metadata) {
  if (!metadata) return std::nullopt;
  return decodeSignIn(*metadata);
}

bool isLiteLLMProvider(const ProviderRef &provider) {
  return provider.id == providerID || provider.canonical == providerID;
}

bool acceptsLiteLLMToken(const std::optional<credential::Value> &credential, const Json &url,
                         const ProviderRef &provider) {
  if (!isLiteLLMProvider(provider)) return true;
  if (!credential) return true;
  const auto *oauth = std::get_if<credential::OAuth>(&*credential);
  if (oauth == nullptr || oauth->methodID != "browser") return true;
  const auto sign = decodeSignIn(oauth->metadata);
  if (!sign) return false;
  if (!url.is_string()) return false;
  const auto gateway = util::gatewayURL(url.get<std::string>(), "/v1");
  return gateway.has_value() && *gateway == sign->baseURL;
}

}  // namespace lazycode::schema::oauth_litellm
