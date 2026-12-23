#include "ai/protocols/utils/open_responses_options.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lazycode::ai::protocols::utils::open_responses_options {

namespace {

const Json *member(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

std::optional<bool> booleanAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (value == nullptr || !value->is_boolean()) return std::nullopt;
  return value->get<bool>();
}

std::optional<std::string> stringAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (value == nullptr || !value->is_string()) return std::nullopt;
  return value->get<std::string>();
}

std::optional<std::string> literalAt(const Json &object, const char *key,
                                     std::initializer_list<const char *> allowed) {
  auto value = stringAt(object, key);
  if (!value) return std::nullopt;
  if (std::find(allowed.begin(), allowed.end(), *value) == allowed.end()) return std::nullopt;
  return value;
}

std::optional<std::map<std::string, std::string>> stringRecordAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (value == nullptr || !value->is_object()) return std::nullopt;
  std::map<std::string, std::string> out;
  for (const auto &[name, item] : value->items()) {
    if (!item.is_string()) return std::nullopt;
    out[name] = item.get<std::string>();
  }
  return out;
}

std::optional<std::vector<std::string>> stringArray(const Json &value) {
  if (!value.is_array()) return std::nullopt;
  std::vector<std::string> out;
  for (const auto &item : value) {
    if (!item.is_string()) return std::nullopt;
    out.push_back(item.get<std::string>());
  }
  return out;
}

std::optional<std::vector<std::string>> stringArrayAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  return value == nullptr ? std::nullopt : stringArray(*value);
}

std::optional<double> integerAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (value == nullptr || !value->is_number()) return std::nullopt;
  const double number = value->get<double>();
  if (std::floor(number) != number) return std::nullopt;
  return number;
}

std::optional<StreamOptions> streamOptionsAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (value == nullptr || !value->is_object()) return std::nullopt;
  StreamOptions out;
  out.includeObfuscation = booleanAt(*value, "includeObfuscation");
  return out;
}

std::optional<AllowedTools> allowedToolsAt(const Json &object, const char *key) {
  const Json *value = member(object, key);
  if (value == nullptr || !value->is_object()) return std::nullopt;
  auto names = stringArrayAt(*value, "toolNames");
  if (!names) return std::nullopt;
  AllowedTools out;
  out.toolNames = std::move(*names);
  out.mode = literalAt(*value, "mode", {"auto", "none", "required"});
  return out;
}

}  // namespace

Options decode(const Json &input) {
  Options out;
  if (!input.is_object()) return out;
  out.store = booleanAt(input, "store");
  out.metadata = stringRecordAt(input, "metadata");
  out.safetyIdentifier = stringAt(input, "safetyIdentifier");
  out.streamOptions = streamOptionsAt(input, "streamOptions");
  if (const auto value = integerAt(input, "topLogprobs"); value && *value >= 0 && *value <= 20)
    out.topLogprobs = value;
  out.reasoningEffort = stringAt(input, "reasoningEffort");
  out.reasoningSummary = literalAt(input, "reasoningSummary", {"auto", "concise", "detailed"});
  out.include = stringArrayAt(input, "include");
  out.textVerbosity = stringAt(input, "textVerbosity");
  out.serviceTier = stringAt(input, "serviceTier");
  out.truncation = literalAt(input, "truncation", {"auto", "disabled"});
  out.allowedTools = allowedToolsAt(input, "allowedTools");
  out.maxToolCalls = integerAt(input, "maxToolCalls");
  out.parallelToolCalls = booleanAt(input, "parallelToolCalls");
  return out;
}

Options resolve(const route::Request &request) {
  Options out = decode(request.native.value_or(Json::object()));
  if (out.include && out.include->empty()) out.include = std::nullopt;
  if (out.allowedTools && !out.allowedTools->toolNames.empty())
    out.allowedTools->mode = out.allowedTools->mode.value_or("auto");
  else
    out.allowedTools = std::nullopt;
  return out;
}

}  // namespace lazycode::ai::protocols::utils::open_responses_options
