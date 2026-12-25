#include "schema/provider_cloudflare.hpp"

namespace lazycode::schema::provider_cloudflare {

namespace {

bool truthy(const std::optional<std::string> &value) { return value && !value->empty(); }

bool hasString(const Json &object, const char *key) {
  if (!object.is_object()) return false;
  const auto found = object.find(key);
  return found != object.end() && found->is_string();
}

Json mergeObjects(const Json &base, const Json &overlay) {
  Json out = base.is_object() ? base : Json::object();
  if (overlay.is_object()) {
    for (const auto &[key, value] : overlay.items()) out[key] = value;
  }
  return out;
}

}  // namespace

std::optional<std::string> stringOption(const Json &options, const std::string &key) {
  if (!options.is_object()) return std::nullopt;
  const auto found = options.find(key);
  if (found == options.end() || !found->is_string()) return std::nullopt;
  return found->get<std::string>();
}

std::optional<std::string> resolveAccountId(const Json &options, const std::optional<std::string> &envAccountId) {
  const auto configured = stringOption(options, "accountId");
  if (configured) return configured;
  return envAccountId;
}

std::string workersEndpoint(const std::string &accountId) {
  return "https://api.cloudflare.com/client/v4/accounts/" + accountId + "/ai/v1";
}

form::StringField workersAccountField() {
  form::StringField field;
  field.key = "accountId";
  field.title = "Enter your Cloudflare Account ID";
  field.placeholder = "e.g. 1234567890abcdef1234567890abcdef";
  field.required = true;
  return field;
}

std::optional<form::Fields> workersForm(const Json &configured,
                                        const std::optional<std::string> &envAccountId) {
  if (hasString(configured, "baseURL")) return std::nullopt;
  const auto accountId = resolveAccountId(configured, envAccountId);
  if (accountId && !accountId->empty()) return std::nullopt;
  form::Fields fields;
  fields.items.push_back(form::Field{workersAccountField()});
  return fields;
}

std::optional<Json> workersSettings(const Json &providerSettings, const Json &loginSettings,
                                    const std::optional<std::string> &package,
                                    const std::optional<std::string> &envAccountId) {
  if (hasString(providerSettings, "baseURL")) return std::nullopt;
  const Json resolved = mergeObjects(mergeObjects(Json::object(), providerSettings), loginSettings);
  const auto accountId = resolveAccountId(resolved, envAccountId);
  if (!truthy(accountId)) return std::nullopt;
  Json out = mergeObjects(Json::object(), providerSettings);
  if (package && *package == workersNativePackage) {
    out["accountId"] = *accountId;
  } else {
    out["baseURL"] = workersEndpoint(*accountId);
  }
  return out;
}

form::StringField gatewayAccountField() {
  form::StringField field;
  field.key = "accountId";
  field.title = "Enter your Cloudflare Account ID";
  field.placeholder = "e.g. 1234567890abcdef1234567890abcdef";
  field.required = true;
  return field;
}

form::StringField gatewayGatewayField() {
  form::StringField field;
  field.key = "gatewayId";
  field.title = "Enter your Cloudflare AI Gateway ID";
  field.placeholder = "e.g. my-gateway";
  field.required = true;
  return field;
}

std::optional<form::Fields> gatewayForm(const Json &configured,
                                        const std::optional<std::string> &envAccountId,
                                        const std::optional<std::string> &envGatewayId) {
  if (hasString(configured, "baseURL")) return std::nullopt;
  const bool accountProvided = truthy(envAccountId) || hasString(configured, "accountId");
  const bool gatewayProvided = truthy(envGatewayId) || hasString(configured, "gatewayId");
  form::Fields fields;
  if (!accountProvided) fields.items.push_back(form::Field{gatewayAccountField()});
  if (!gatewayProvided) fields.items.push_back(form::Field{gatewayGatewayField()});
  if (fields.items.empty()) return std::nullopt;
  return fields;
}

std::optional<Json> gatewaySettings(const Json &providerSettings, const Json &loginSettings,
                                    const std::optional<std::string> &envAccountId,
                                    const std::optional<std::string> &envGatewayId) {
  const bool loginHasSettings = loginSettings.is_object() && !loginSettings.empty();
  if (!truthy(envAccountId) && !truthy(envGatewayId) && !loginHasSettings) return std::nullopt;
  if (hasString(providerSettings, "baseURL")) return std::nullopt;
  Json out = Json::object();
  if (truthy(envAccountId)) out["accountId"] = *envAccountId;
  if (truthy(envGatewayId)) out["gatewayId"] = *envGatewayId;
  out = mergeObjects(out, providerSettings);
  out = mergeObjects(out, loginSettings);
  return out;
}

}  // namespace lazycode::schema::provider_cloudflare
