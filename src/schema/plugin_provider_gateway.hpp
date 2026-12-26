#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "schema/connection.hpp"
#include "schema/credential.hpp"
#include "schema/identity.hpp"
#include "util/provider_gateway.hpp"
#include "util/result.hpp"

namespace lazycode::schema::plugin_provider_gateway {

using Headers = identity::Headers;

// A secret's fingerprint for a cache or change key, or an empty string without one.
std::string fingerprint(const std::optional<std::string> &secret);

struct ModelRecord {
  bool enabled = false;

  bool operator==(const ModelRecord &) const = default;
};

// Looks up a provider's model by catalog/provider ID and model ID.
using ModelLookup = std::function<std::optional<ModelRecord>(const std::string &providerID,
                                                              const std::string &modelID)>;

// A gateway model ID's entry on models.dev, from the catalog a `<provider>/`
// prefix names, then the model makers'. A Portkey-style `@<slug>/` prefix
// names no catalog. `self` is never looked in.
std::optional<ModelRecord> catalogModel(const ModelLookup &getModel, const std::string &id,
                                        const std::string &self);

// The Identity service methods chatAuth reads.
struct IdentityService {
  std::function<Result<std::string, identity::Error>(const std::string &identity)> token;
  std::function<Result<std::optional<Headers>, identity::Error>(const std::optional<Headers> &headers)> headers;
};

struct ActiveCredential {
  std::optional<connection::Info> connection;
  std::optional<credential::Value> credential;
};

struct ChatAuthInput {
  std::string integrationID;
  std::optional<std::string> identity;
  Headers headers;
  std::optional<std::string> apiKey;
};

struct ChatAuthResult {
  std::optional<connection::Info> connection;
  Headers headers;
  std::string secret;

  bool operator==(const ChatAuthResult &) const = default;
};

// What a chat request to a provider authenticates with. A named identity sends
// what Identity.requestHeaders gives chat and never a key; otherwise the
// active connection's key or sign-in, else apiKey, goes in a bearer header.
Result<ChatAuthResult, identity::Error> chatAuth(
    const ChatAuthInput &input, const IdentityService &identities,
    const std::function<ActiveCredential(const std::string &integrationID)> &activeCredential);

}  // namespace lazycode::schema::plugin_provider_gateway
