#include "schema/provider_openrouter.hpp"

#include <cctype>
#include <string>
#include <utility>

#include "schema/provider_configured.hpp"
#include "util/shared_cache.hpp"
#include "util/url.hpp"

namespace lazycode::schema::provider_openrouter {

namespace {

std::string trimSpace(std::string value) {
  std::size_t start = 0;
  while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start])) != 0) start++;
  std::size_t end = value.size();
  while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) end--;
  return value.substr(start, end - start);
}

std::optional<std::string> configuredBaseURL(const std::optional<provider::Settings> &settings) {
  if (!settings) return std::nullopt;
  const auto found = settings->rest.find("baseURL");
  if (found == settings->rest.end() || !found->second.is_string()) return std::nullopt;
  return found->second.get<std::string>();
}

}  // namespace

const std::map<std::string, std::string> &refererHeaders() {
  static const std::map<std::string, std::string> headers = {
      {"HTTP-Referer", "https://opencode.ai/"}, {"X-Title", "opencode"}};
  return headers;
}

std::optional<std::string> resolveBaseURL(const std::optional<std::string> &input) {
  if (!input) return std::string(defaultBaseURL);
  std::string trimmed = trimSpace(*input);
  if (trimmed.empty()) return std::string(defaultBaseURL);
  while (!trimmed.empty() && trimmed.back() == '/') trimmed.pop_back();
  const auto parsed = util::Url::parse(trimmed);
  if (!parsed) return std::nullopt;
  if (parsed->scheme() != "http" && parsed->scheme() != "https") return std::nullopt;
  return trimmed;
}

std::string configKey(const std::optional<provider::Settings> &settings) {
  const std::string base = resolveBaseURL(configuredBaseURL(settings)).value_or("");
  const auto apiKey = provider_configured::configuredAPIKey(settings);
  return base + ":" + (apiKey ? util::shared_cache::fingerprint(*apiKey) : std::string());
}

std::string modelsKey(const std::optional<connection::Info> &connection, std::string_view apiKey,
                      std::string_view baseURL) {
  const std::string access = connection::key(connection).value_or("settings");
  return "openrouter:" + access + ":" + util::shared_cache::fingerprint(apiKey) + ":" + std::string(baseURL);
}

UserModelsRequest userModelsRequest(std::string_view baseURL, std::string_view apiKey, const util::app::Info &app) {
  UserModelsRequest request;
  request.url = std::string(baseURL) + "/models/user?output_modalities=all";
  request.headers = {
      {"Accept", "application/json"},
      {"Authorization", "Bearer " + std::string(apiKey)},
      {"HTTP-Referer", "https://opencode.ai/"},
      {"User-Agent", util::app::useragent(app)},
      {"X-Title", "opencode"},
  };
  return request;
}

lazycode::Result<std::vector<std::string>, std::string> decodeUserModels(const Json &body) {
  using Decoded = lazycode::Result<std::vector<std::string>, std::string>;
  if (!body.is_object()) return Decoded::err("OpenRouter user models response must be an object");
  const auto data = body.find("data");
  if (data == body.end() || !data->is_array())
    return Decoded::err("OpenRouter user models response must contain a data array");
  std::vector<std::string> ids;
  std::set<std::string> seen;
  for (const auto &item : *data) {
    if (!item.is_object()) continue;
    const auto id = item.find("id");
    if (id == item.end() || !id->is_string()) continue;
    const std::string value = id->get<std::string>();
    if (value.empty() || !seen.insert(value).second) continue;
    ids.push_back(value);
  }
  return Decoded::ok(std::move(ids));
}

void applyProviderHeaders(Catalog &catalog) {
  for (auto &provider : catalog.providers) {
    if (!provider.package || *provider.package != providerPackage) continue;
    std::map<std::string, std::string> headers;
    if (provider.headers) headers = *provider.headers;
    for (const auto &[key, value] : refererHeaders()) headers[key] = value;
    provider.headers = std::move(headers);
  }
}

void filterModels(Catalog &catalog, const std::optional<AllowedModels> &allowed) {
  if (!allowed) return;
  std::vector<ModelRef> kept;
  kept.reserve(catalog.models.size());
  for (const auto &model : catalog.models) {
    if (model.providerID != "openrouter") {
      kept.push_back(model);
      continue;
    }
    const std::string identity = model.modelID ? *model.modelID : model.id;
    if (allowed->find(identity) != allowed->end()) kept.push_back(model);
  }
  catalog.models = std::move(kept);
}

}  // namespace lazycode::schema::provider_openrouter
