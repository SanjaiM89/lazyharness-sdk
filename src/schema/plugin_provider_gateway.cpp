#include "schema/plugin_provider_gateway.hpp"

#include <algorithm>
#include <vector>

namespace lazycode::schema::plugin_provider_gateway {
namespace {

std::optional<std::string> catalogAlias(const std::string &prefix) {
  static const std::map<std::string, std::string> aliases = {
      {"bedrock", "amazon-bedrock"},
      {"fireworks", "fireworks-ai"},
      {"gemini", "google"},
      {"opencode-zen", "opencode"},
      {"vertex", "google-vertex"},
  };
  const auto found = aliases.find(prefix);
  if (found == aliases.end()) return std::nullopt;
  return found->second;
}

const std::vector<std::string> &makers() {
  static const std::vector<std::string> value = {"openai", "anthropic", "google", "xai", "mistral", "deepseek"};
  return value;
}

}  // namespace

std::string fingerprint(const std::optional<std::string> &secret) {
  return lazycode::util::provider_gateway::fingerprint(secret ? std::optional<std::string_view>(*secret)
                                                               : std::nullopt);
}

std::optional<ModelRecord> catalogModel(const ModelLookup &getModel, const std::string &id,
                                        const std::string &self) {
  const std::size_t slash = id.find('/');
  const bool hasPrefix = slash != std::string::npos && slash > 0 && id.front() != '@';
  const std::optional<std::string> prefix = hasPrefix ? std::optional<std::string>(id.substr(0, slash)) : std::nullopt;
  const std::string bare = slash != std::string::npos ? id.substr(slash + 1) : id;
  std::optional<std::string> own;
  if (prefix) own = catalogAlias(*prefix).value_or(*prefix);

  std::vector<std::string> catalogs;
  if (own && *own != self) catalogs.push_back(*own);
  for (const std::string &maker : makers()) {
    if (own && maker == *own) continue;
    if (maker == self) continue;
    catalogs.push_back(maker);
  }

  const std::vector<std::string> candidates = {id, bare};
  for (const std::string &candidate : candidates) {
    for (const std::string &catalog : catalogs) {
      if (!getModel) continue;
      auto model = getModel(catalog, candidate);
      if (model && model->enabled) return model;
    }
  }
  return std::nullopt;
}

Result<ChatAuthResult, identity::Error> chatAuth(
    const ChatAuthInput &input, const IdentityService &identities,
    const std::function<ActiveCredential(const std::string &integrationID)> &activeCredential) {
  if (input.identity) {
    const std::string &named = *input.identity;
    auto token = identities.token ? identities.token(named)
                                  : Result<std::string, identity::Error>::err(identity::NotFoundError{named});
    if (!token.hasValue()) return Result<ChatAuthResult, identity::Error>::err(token.error());
    auto filled = identities.headers ? identities.headers(input.headers)
                                     : Result<std::optional<Headers>, identity::Error>::ok(std::nullopt);
    if (!filled.hasValue()) return Result<ChatAuthResult, identity::Error>::err(filled.error());
    auto headers = identity::requestHeaders(identity::RequestHeadersInput{
        .identity = named,
        .token = token.value(),
        .headers = input.headers,
        .filled = filled.value(),
    });
    return Result<ChatAuthResult, identity::Error>::ok(ChatAuthResult{
        .connection = std::nullopt,
        .headers = headers.value_or(Headers{}),
        .secret = "identity:" + named,
    });
  }

  ActiveCredential active = activeCredential ? activeCredential(input.integrationID) : ActiveCredential{};
  std::optional<std::string> key;
  bool oauth = false;
  if (active.credential) {
    if (const auto *stored = std::get_if<credential::Key>(&*active.credential)) {
      key = stored->key;
    } else if (const auto *storedOAuth = std::get_if<credential::OAuth>(&*active.credential)) {
      key = storedOAuth->access;
      oauth = true;
    } else {
      key = input.apiKey;
    }
  } else {
    key = input.apiKey;
  }
  auto filled = identities.headers ? identities.headers(input.headers)
                                   : Result<std::optional<Headers>, identity::Error>::ok(std::nullopt);
  if (!filled.hasValue()) return Result<ChatAuthResult, identity::Error>::err(filled.error());
  Headers headers = filled.value().value_or(Headers{});
  if (key && !key->empty()) headers = identity::bearer(headers, *key);
  const std::string secret = oauth ? "sign-in" : fingerprint(key);
  return Result<ChatAuthResult, identity::Error>::ok(ChatAuthResult{
      .connection = active.connection,
      .headers = std::move(headers),
      .secret = secret,
  });
}

}  // namespace lazycode::schema::plugin_provider_gateway
