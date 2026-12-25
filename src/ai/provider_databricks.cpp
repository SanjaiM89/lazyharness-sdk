#include "ai/provider_databricks.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string_view>

namespace lazycode::ai::provider_plugin::databricks {
namespace {

std::optional<std::string> processEnv(const std::string &name) {
  const char *value = std::getenv(name.c_str());
  if (value == nullptr) return std::nullopt;
  return std::string(value);
}

bool startsWithIgnoreCase(std::string_view value, std::string_view prefix) {
  if (value.size() < prefix.size()) return false;
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(value[i])) !=
        std::tolower(static_cast<unsigned char>(prefix[i])))
      return false;
  }
  return true;
}

std::string replaceAll(std::string value, const std::string &from, const std::string &to) {
  if (from.empty()) return value;
  std::size_t position = 0;
  while ((position = value.find(from, position)) != std::string::npos) {
    value.replace(position, from.size(), to);
    position += to.size();
  }
  return value;
}

}  // namespace

std::optional<std::string> normalizeHost(const std::optional<std::string> &raw) {
  if (!raw) return std::nullopt;
  std::string host = *raw;
  if (startsWithIgnoreCase(host, "https://"))
    host.erase(0, 8);
  else if (startsWithIgnoreCase(host, "http://"))
    host.erase(0, 7);
  while (!host.empty() && host.back() == '/') host.pop_back();
  if (host.empty()) return std::nullopt;
  return host;
}

void applyProvider(Catalog &catalog, const EnvLookup &env) {
  const auto lookup = env ? env : EnvLookup(processEnv);
  const auto hostValue = lookup("DATABRICKS_HOST");
  if (!hostValue) return;
  const auto host = normalizeHost(hostValue);
  if (!host) return;

  const auto provider = catalog.providers.find("databricks");
  if (provider == catalog.providers.end()) return;
  auto &providerValue = provider->second;
  if (!providerValue.settings.is_object()) return;
  const auto baseURL = providerValue.settings.find("baseURL");
  if (baseURL == providerValue.settings.end() || !baseURL->is_string()) return;
  const std::string value = baseURL->get<std::string>();
  const std::string placeholder = "${DATABRICKS_HOST}";
  if (value.find(placeholder) == std::string::npos) return;
  providerValue.settings["baseURL"] = replaceAll(value, placeholder, *host);
}

void applyIntegration(Catalog &catalog) {
  auto &integration = catalog.integrations["databricks"];
  integration.id = "databricks";
  const Json method = Json{{"type", "env"}, {"names", Json::array({"DATABRICKS_TOKEN"})}};
  const auto existing = std::find_if(integration.methods.begin(), integration.methods.end(),
                                     [](const Json &candidate) {
                                       return candidate.is_object() && candidate.value("type", "") == "env";
                                     });
  if (existing == integration.methods.end())
    integration.methods.push_back(method);
  else
    *existing = method;
}

void applyModels(Catalog &catalog) {
  for (auto &model : catalog.models) {
    if (model.providerID != "databricks") continue;
    const std::string identity = model.modelID ? *model.modelID : model.id;
    if (identity.find("claude") == std::string::npos) continue;
    Json compatibility = Json::object();
    compatibility["cacheFormat"] = "anthropic";
    if (model.compatibility.is_object()) {
      for (const auto &[key, value] : model.compatibility.items()) compatibility[key] = value;
    }
    model.compatibility = std::move(compatibility);
  }
}

void applyPlugin(Catalog &catalog, const EnvLookup &env) {
  applyIntegration(catalog);
  applyProvider(catalog, env);
  applyModels(catalog);
}

}  // namespace lazycode::ai::provider_plugin::databricks
