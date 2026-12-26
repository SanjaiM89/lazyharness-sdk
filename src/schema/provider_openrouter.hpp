#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/connection.hpp"
#include "schema/provider.hpp"
#include "util/app.hpp"
#include "util/result.hpp"

// Helper logic from the OpenRouter provider plugin: legacy referer headers,
// base URL normalization, cache keys and the user-models request. The plugin
// host, shared cache and HTTP wiring remain pending.
namespace lazycode::schema::provider_openrouter {

inline constexpr std::string_view integrationID = "openrouter";
inline constexpr std::string_view providerPackage = "@opencode/ai/providers/openrouter";
inline constexpr std::string_view defaultBaseURL = "https://openrouter.ai/api/v1";

// HTTP-Referer and X-Title sent with every OpenRouter request.
const std::map<std::string, std::string> &refererHeaders();

// The trimmed configured base URL, the default for an empty string, or nullopt
// when the value is not an http(s) URL.
std::optional<std::string> resolveBaseURL(const std::optional<std::string> &input);

// `${resolveBaseURL(settings?.baseURL) ?? ""}:${apiKey ? fingerprint(apiKey) : ""}`.
std::string configKey(const std::optional<provider::Settings> &settings);

// `openrouter:${access}:${fingerprint(apiKey)}:${baseURL}` where the access is
// the connection key or "settings" when no connection is active.
std::string modelsKey(const std::optional<connection::Info> &connection, std::string_view apiKey,
                      std::string_view baseURL);

struct UserModelsRequest {
  std::string method = "GET";
  std::string url;
  std::map<std::string, std::string> headers;

  bool operator==(const UserModelsRequest &) const = default;
};

// GET `${baseURL}/models/user?output_modalities=all` with accept, bearer and
// referer headers.
UserModelsRequest userModelsRequest(std::string_view baseURL, std::string_view apiKey, const util::app::Info &app);

using AllowedModels = std::set<std::string>;

// The strict `{ data: [...] }` envelope, skipping malformed entries and
// keeping duplicate IDs once in first-seen order.
lazycode::Result<std::vector<std::string>, std::string> decodeUserModels(const Json &body);

// The catalog rows the transforms edit.
struct Provider {
  std::string id;
  std::optional<std::string> package;
  std::optional<std::map<std::string, std::string>> headers;

  bool operator==(const Provider &) const = default;
};

struct ModelRef {
  std::string providerID;
  std::string id;
  std::optional<std::string> modelID;

  bool operator==(const ModelRef &) const = default;
};

struct Catalog {
  std::vector<Provider> providers;
  std::vector<ModelRef> models;
};

// Adds the legacy referer headers to providers using the OpenRouter package.
void applyProviderHeaders(Catalog &catalog);

// Removes OpenRouter models outside `allowed`; nullopt leaves the catalog unchanged.
void filterModels(Catalog &catalog, const std::optional<AllowedModels> &allowed);

}  // namespace lazycode::schema::provider_openrouter
