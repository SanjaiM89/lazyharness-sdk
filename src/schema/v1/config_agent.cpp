#include "schema/v1/config_agent.hpp"

namespace lazycode::schema::config_agent_v1 {

namespace {

[[noreturn]] void fail(std::string message) {
  throw DecodeFailure{DecodeError{{Issue{"", std::move(message)}}}};
}

bool isKnownKey(std::string_view key) {
  return key == "name" || key == "model" || key == "variant" || key == "temperature" || key == "top_p" ||
         key == "prompt" || key == "tools" || key == "disable" || key == "description" || key == "mode" ||
         key == "hidden" || key == "options" || key == "color" || key == "steps" || key == "maxSteps" ||
         key == "permission";
}

bool isNamedColor(std::string_view value) {
  return value == "primary" || value == "secondary" || value == "accent" || value == "success" ||
         value == "warning" || value == "error" || value == "info";
}

template <class T>
std::optional<T> optionalField(const OrderedJson &value, const char *key) {
  const auto found = value.find(key);
  if (found == value.end()) return std::nullopt;
  if (found->is_null()) fail("expected " + std::string(key) + " to be a value, got null");
  return decodeValue<T>(*found);
}

int64_t positiveInt(const OrderedJson &value, const char *key) {
  const auto found = value.find(key);
  if (found == value.end()) fail("missing required property " + std::string(key));
  if (found->is_null()) fail("expected " + std::string(key) + " to be a value, got null");
  const int64_t number = decodeValue<int64_t>(*found);
  if (number <= 0) fail("expected " + std::string(key) + " to be a positive integer");
  return number;
}

std::vector<std::pair<std::string, bool>> decodeTools(const OrderedJson &value) {
  if (!value.is_object()) fail("expected an object");
  std::vector<std::pair<std::string, bool>> out;
  out.reserve(value.size());
  for (const auto &[key, item] : value.items()) {
    if (!item.is_boolean()) fail("expected an object of booleans");
    out.emplace_back(key, item.get<bool>());
  }
  return out;
}

void mapSet(std::vector<std::pair<std::string, config_permission_v1::Rule>> &entries, const std::string &key,
            config_permission_v1::Rule rule) {
  for (auto &[existing, current] : entries) {
    if (existing == key) {
      current = std::move(rule);
      return;
    }
  }
  entries.emplace_back(key, std::move(rule));
}

void normalize(Info &info) {
  std::map<std::string, Json> options;
  if (info.options) options = *info.options;
  for (const auto &[key, value] : info.rest) {
    if (!isKnownKey(key)) options[key] = value;
  }
  info.options = std::move(options);

  std::vector<std::pair<std::string, config_permission_v1::Rule>> permission;
  if (info.tools) {
    for (const auto &[tool, enabled] : *info.tools) {
      const std::string action = tool == "write" || tool == "patch" ? "edit" : tool;
      mapSet(permission, action,
             config_permission_v1::Rule(enabled ? permission::Effect::allow : permission::Effect::deny));
    }
  }
  if (info.permission) {
    for (const auto &[key, rule] : *info.permission) mapSet(permission, key, rule);
  }
  info.permission = std::move(permission);

  if (!info.steps && info.maxSteps) info.steps = info.maxSteps;
}

}  // namespace

bool isValidColor(std::string_view value) {
  if (isNamedColor(value)) return true;
  if (value.size() != 7 || value[0] != '#') return false;
  for (size_t index = 1; index < value.size(); index++) {
    const char letter = value[index];
    const bool hex = (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'f') ||
                     (letter >= 'A' && letter <= 'F');
    if (!hex) return false;
  }
  return true;
}

Info decode(const OrderedJson &value) {
  if (!value.is_object()) fail("expected an agent configuration object");
  Info out;
  out.model = optionalField<std::string>(value, "model");
  out.variant = optionalField<std::string>(value, "variant");
  out.temperature = optionalField<double>(value, "temperature");
  out.top_p = optionalField<double>(value, "top_p");
  out.prompt = optionalField<std::string>(value, "prompt");
  if (const auto found = value.find("tools"); found != value.end()) {
    if (found->is_null()) fail("expected tools to be a value, got null");
    out.tools = decodeTools(*found);
  }
  out.disable = optionalField<bool>(value, "disable");
  out.description = optionalField<std::string>(value, "description");
  out.mode = optionalField<agent::Mode>(value, "mode");
  out.hidden = optionalField<bool>(value, "hidden");
  out.options = optionalField<std::map<std::string, Json>>(value, "options");
  if (const auto found = value.find("color"); found != value.end()) {
    if (found->is_null()) fail("expected color to be a value, got null");
    const std::string color = decodeValue<std::string>(*found);
    if (!isValidColor(color)) fail("expected a hex color or theme color");
    out.color = color;
  }
  if (value.contains("steps")) out.steps = positiveInt(value, "steps");
  if (value.contains("maxSteps")) out.maxSteps = positiveInt(value, "maxSteps");
  if (const auto found = value.find("permission"); found != value.end()) {
    if (found->is_null()) fail("expected permission to be a value, got null");
    out.permission = config_permission_v1::decode(*found);
  }
  for (const auto &[key, item] : value.items()) {
    if (isKnownKey(key) && key != "name") continue;
    out.rest.emplace(key, Json(item));
  }
  normalize(out);
  return out;
}

Info decode(const Json &value) {
  OrderedJson ordered = value;
  return decode(ordered);
}

Json encode(const Info &value) {
  Json out = Json::object();
  put(out, "model", value.model);
  put(out, "variant", value.variant);
  put(out, "temperature", value.temperature);
  put(out, "top_p", value.top_p);
  put(out, "prompt", value.prompt);
  if (value.tools) {
    Json tools = Json::object();
    for (const auto &[key, enabled] : *value.tools) tools[key] = enabled;
    out["tools"] = std::move(tools);
  }
  put(out, "disable", value.disable);
  put(out, "description", value.description);
  put(out, "mode", value.mode);
  put(out, "hidden", value.hidden);
  put(out, "options", value.options);
  put(out, "color", value.color);
  put(out, "steps", value.steps);
  put(out, "maxSteps", value.maxSteps);
  put(out, "permission", value.permission);
  for (const auto &[key, item] : value.rest) out[key] = item;
  return out;
}

}  // namespace lazycode::schema::config_agent_v1

namespace lazycode::schema {
namespace cav1 = config_agent_v1;

cav1::Info Codec<cav1::Info>::decode(const Json &value) { return cav1::decode(value); }

Json Codec<cav1::Info>::encode(const cav1::Info &value) { return cav1::encode(value); }

}  // namespace lazycode::schema
