#include "schema/provider_openai_subscription.hpp"

#include <algorithm>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::provider_openai_subscription {

namespace {

[[noreturn]] void fail(std::string path, std::string message) {
  throw DecodeFailure{DecodeError{{Issue{std::move(path), std::move(message)}}}};
}

const Json *requiredField(const Json &object, std::string_view key, const std::string &prefix) {
  if (!object.is_object()) fail(prefix, "expected object");
  const auto found = object.find(std::string(key));
  if (found == object.end()) fail(prefix + std::string(key), "missing required property");
  return &*found;
}

std::string requiredString(const Json &object, std::string_view key, const std::string &prefix = "") {
  const Json *value = requiredField(object, key, prefix);
  if (!value->is_string()) fail(prefix + std::string(key), "expected string");
  return value->get<std::string>();
}

bool requiredBool(const Json &object, std::string_view key, const std::string &prefix = "") {
  const Json *value = requiredField(object, key, prefix);
  if (!value->is_boolean()) fail(prefix + std::string(key), "expected boolean");
  return value->get<bool>();
}

}  // namespace

const std::map<std::string, std::string> &speeds() {
  static const std::map<std::string, std::string> table = {{"fast", "priority"}, {"ultrafast", "ultrafast"}};
  return table;
}

bool allowed(const std::map<std::string, std::vector<std::string>> &listed, const ModelRef &model) {
  const std::string base = model.modelID ? *model.modelID : model.id;
  const auto found = listed.find(base);
  if (found == listed.end()) return false;
  const std::vector<std::string> &tiers = found->second;
  if (model.id == base) return true;
  if (model.id.rfind(base + "-", 0) != 0) return false;
  const std::string suffix = model.id.substr(base.size() + 1);
  const auto speed = speeds().find(suffix);
  if (speed == speeds().end()) return false;
  for (const auto &tier : tiers) {
    if (tier == speed->second) return true;
  }
  return false;
}

ListedResponse parseListed(const Json &value) {
  const Json *models = requiredField(value, "models", "");
  if (!models->is_array()) fail("models", "expected array");
  ListedResponse out;
  for (size_t index = 0; index < models->size(); ++index) {
    const Json &item = (*models)[index];
    const std::string prefix = "models[" + std::to_string(index) + "].";
    if (!item.is_object()) fail("models[" + std::to_string(index) + "]", "expected object");
    ListedModel model;
    model.slug = requiredString(item, "slug", prefix);
    model.visibility = requiredString(item, "visibility", prefix);
    model.supported_in_api = requiredBool(item, "supported_in_api", prefix);
    const auto tiers = item.find("service_tiers");
    if (tiers != item.end()) {
      if (!tiers->is_array()) fail(prefix + "service_tiers", "expected array");
      std::vector<ServiceTier> decoded;
      decoded.reserve(tiers->size());
      for (size_t tierIndex = 0; tierIndex < tiers->size(); ++tierIndex) {
        const Json &tier = (*tiers)[tierIndex];
        const std::string tierPrefix = prefix + "service_tiers[" + std::to_string(tierIndex) + "].";
        ServiceTier entry;
        entry.id = requiredString(tier, "id", tierPrefix);
        decoded.push_back(std::move(entry));
      }
      model.service_tiers = std::move(decoded);
    }
    out.models.push_back(std::move(model));
  }
  return out;
}

lazycode::Result<std::map<std::string, std::vector<std::string>>, std::string> listedModels(
    const ListedResponse &response) {
  std::map<std::string, std::vector<std::string>> out;
  bool any = false;
  for (const auto &model : response.models) {
    if (model.visibility != "list" || !model.supported_in_api) continue;
    any = true;
    std::vector<std::string> tiers;
    if (model.service_tiers) {
      tiers.reserve(model.service_tiers->size());
      for (const auto &tier : *model.service_tiers) tiers.push_back(tier.id);
      std::sort(tiers.begin(), tiers.end());
    }
    out[model.slug] = std::move(tiers);
  }
  if (!any) return lazycode::Result<std::map<std::string, std::vector<std::string>>, std::string>::err(
                    "The account lists no models");
  return lazycode::Result<std::map<std::string, std::vector<std::string>>, std::string>::ok(std::move(out));
}

}  // namespace lazycode::schema::provider_openai_subscription
