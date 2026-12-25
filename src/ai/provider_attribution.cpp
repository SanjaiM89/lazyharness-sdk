#include "ai/provider_attribution.hpp"

#include <algorithm>
#include <string>

namespace lazycode::ai::provider_plugin::attribution {

namespace {

const std::map<std::string, std::string> &referer() {
  static const std::map<std::string, std::string> headers = {
      {"HTTP-Referer", "https://opencode.ai/"},
      {"X-Title", "opencode"},
  };
  return headers;
}

const Rule &ruleFor(const char *id, const char *package, std::optional<std::string> baseURL,
                    std::map<std::string, std::string> headers, bool userWinsAll = false,
                    std::vector<std::string> userWins = {}, bool configuredOnly = false,
                    bool activeOnly = false) {
  static std::map<std::string, Rule> rules;
  const auto found = rules.find(id);
  if (found != rules.end()) return found->second;
  Rule rule;
  rule.id = id;
  rule.package = package;
  rule.baseURL = std::move(baseURL);
  rule.headers = std::move(headers);
  rule.userWinsAll = userWinsAll;
  rule.userWins = std::move(userWins);
  rule.configuredOnly = configuredOnly;
  rule.activeOnly = activeOnly;
  return rules.emplace(id, std::move(rule)).first->second;
}

bool matches(const Provider &provider, const Rule &rule, const std::set<std::string> &configured) {
  if (rule.activeOnly && provider.activation && *provider.activation == "disabled") return false;
  if (!provider.package || *provider.package != rule.package) return false;
  if (rule.baseURL) {
    if (!provider.settings.is_object()) return false;
    const auto baseURL = provider.settings.find("baseURL");
    if (baseURL == provider.settings.end() || !baseURL->is_string()) return false;
    if (baseURL->get<std::string>() != *rule.baseURL) return false;
  }
  if (rule.configuredOnly && !configured.contains(provider.id)) return false;
  return true;
}

}  // namespace

const Rule &cerebrasRule() {
  return ruleFor("opencode.provider.cerebras", "@opencode/ai/providers/cerebras", std::nullopt,
                 {{"X-Cerebras-3rd-Party-Integration", "opencode"}});
}

const Rule &kiloRule() {
  return ruleFor("opencode.provider.kilo", "@opencode/ai/providers/openai-compatible",
                 std::string("https://api.kilo.ai/api/gateway"), referer());
}

const Rule &llmgatewayRule() {
  auto headers = referer();
  headers["X-Source"] = "opencode";
  return ruleFor("opencode.provider.llmgateway", "@opencode/ai/providers/openai-compatible",
                 std::string("https://api.llmgateway.io/v1"), std::move(headers), false, {},
                 true, true);
}

const Rule &nvidiaRule() {
  auto headers = referer();
  headers["X-BILLING-INVOKE-ORIGIN"] = "OpenCode";
  return ruleFor("opencode.provider.nvidia", "@opencode/ai/providers/openai-compatible",
                 std::string("https://integrate.api.nvidia.com/v1"), std::move(headers), false,
                 {"X-BILLING-INVOKE-ORIGIN"});
}

const Rule &zenmuxRule() {
  return ruleFor("opencode.provider.zenmux", "@opencode/ai/providers/openai-compatible",
                 std::string("https://zenmux.ai/api/v1"), referer(), true);
}

std::map<std::string, std::string> stamp(
    const Rule &rule, const std::optional<std::map<std::string, std::string>> &current) {
  const std::set<std::string> kept =
      rule.userWinsAll ? std::set<std::string>([&rule]() {
        std::set<std::string> keys;
        for (const auto &[key, value] : rule.headers) keys.insert(key);
        return keys;
      }())
                       : std::set<std::string>(rule.userWins.begin(), rule.userWins.end());
  std::map<std::string, std::string> headers = current.value_or(std::map<std::string, std::string>{});
  for (const auto &[key, value] : rule.headers) {
    if (kept.contains(key) && current && current->contains(key)) continue;
    headers[key] = value;
  }
  return headers;
}

void apply(const Rule &rule, Catalog &catalog, const std::set<std::string> &configured) {
  for (auto &[id, provider] : catalog.providers) {
    if (!matches(provider, rule, configured)) continue;
    provider.headers = stamp(rule, provider.headers);
  }
}

void applyCerebras(Catalog &catalog) { apply(cerebrasRule(), catalog); }
void applyKilo(Catalog &catalog) { apply(kiloRule(), catalog); }
void applyLLMGateway(Catalog &catalog, const std::set<std::string> &configured) {
  apply(llmgatewayRule(), catalog, configured);
}
void applyNvidia(Catalog &catalog) { apply(nvidiaRule(), catalog); }
void applyZenmux(Catalog &catalog) { apply(zenmuxRule(), catalog); }

const std::vector<std::string> &registeredPluginIds() {
  static const std::vector<std::string> ids = {
      "opencode.provider.cerebras", "opencode.provider.kilo", "opencode.provider.llmgateway",
      "opencode.provider.nvidia",   "opencode.provider.zenmux",
  };
  return ids;
}

}  // namespace lazycode::ai::provider_plugin::attribution
