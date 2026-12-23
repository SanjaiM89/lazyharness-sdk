#include "ai/protocols/utils/gemini_json_schema.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace lazycode::ai::protocols::utils::gemini_json_schema {

namespace {

bool isRecord(const Json &value) { return value.is_object(); }

// Number(value) > 0, for the minItems check.
bool positive(const Json &value) {
  if (value.is_number()) return value.get<double>() > 0;
  if (value.is_string()) {
    const std::string text = value.get<std::string>();
    char *end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    return end != nullptr && *end == '\0' && parsed > 0;
  }
  return false;
}

Json normalizeNode(const Json &schema) {
  if (schema.is_array()) {
    Json out = Json::array();
    for (const auto &item : schema) out.push_back(normalizeNode(item));
    return out;
  }
  if (!isRecord(schema)) return schema;

  const Json *properties =
      schema.contains("properties") && schema["properties"].is_object() ? &schema["properties"] : nullptr;
  Json out = Json::object();
  for (const auto &[key, value] : schema.items()) {
    if (VALUES.count(key) != 0) {
      out[key] = value;
      continue;
    }
    if (SCHEMA_MAPS.count(key) != 0 && isRecord(value)) {
      out[key] = mapValues(value, [](const Json &item, const std::string &) { return normalizeNode(item); });
      continue;
    }
    // `required` may only name declared properties.
    if (key == "required" && properties != nullptr && value.is_array()) {
      Json kept = Json::array();
      for (const auto &name : value) {
        if (name.is_string() && properties->contains(name.get<std::string>())) kept.push_back(name);
      }
      out[key] = kept;
      continue;
    }
    // Draft-04 boolean exclusive bounds become the numeric form.
    if (key == "exclusiveMinimum" && value.is_boolean()) {
      if (value.get<bool>() && schema.contains("minimum") && schema["minimum"].is_number())
        out[key] = schema["minimum"];
      continue;
    }
    if (key == "exclusiveMaximum" && value.is_boolean()) {
      if (value.get<bool>() && schema.contains("maximum") && schema["maximum"].is_number())
        out[key] = schema["maximum"];
      continue;
    }
    if (key == "minimum" && schema.contains("exclusiveMinimum") && schema["exclusiveMinimum"] == true) continue;
    if (key == "maximum" && schema.contains("exclusiveMaximum") && schema["exclusiveMaximum"] == true) continue;
    // Draft-07 tuples (`items` array plus `additionalItems`) are `prefixItems`
    // plus `items` in 2020-12.
    if (key == "items" && value.is_array()) {
      Json prefix = Json::array();
      for (const auto &item : value) prefix.push_back(normalizeNode(item));
      out["prefixItems"] = std::move(prefix);
      continue;
    }
    if (key == "additionalItems" && schema.contains("items") && schema["items"].is_array()) {
      out["items"] = normalizeNode(value);
      continue;
    }
    out[key] = normalizeNode(value);
  }
  return out;
}

// Gemini accepts a recursive `$ref` only when the loop passes through an
// optional property or a potentially empty array `items`.
Json cutLoops(const Json &schema, const std::string &target, bool safe) {
  if (schema.is_array()) {
    Json out = Json::array();
    for (const auto &item : schema) out.push_back(cutLoops(item, target, safe));
    return out;
  }
  if (!isRecord(schema)) return schema;
  if (schema.contains("$ref") && schema["$ref"] == target && !safe) return Json::object();

  std::vector<std::string> required;
  if (schema.contains("required") && schema["required"].is_array()) {
    for (const auto &name : schema["required"]) {
      if (name.is_string()) required.push_back(name.get<std::string>());
    }
  }

  return mapValues(schema, [&](const Json &value, const std::string &key) -> Json {
    if (VALUES.count(key) != 0) return value;
    if (key == "items") {
      const bool nonEmpty = schema.contains("minItems") && positive(schema["minItems"]);
      return cutLoops(value, target, safe || !nonEmpty);
    }
    if (key == "properties" && isRecord(value)) {
      return mapValues(value, [&](const Json &child, const std::string &name) {
        const bool optional = std::find(required.begin(), required.end(), name) == required.end();
        return cutLoops(child, target, safe || optional);
      });
    }
    if (SCHEMA_MAPS.count(key) != 0 && isRecord(value)) {
      return mapValues(value, [&](const Json &child, const std::string &) { return cutLoops(child, target, safe); });
    }
    return cutLoops(value, target, safe);
  });
}

}  // namespace

Json mapValues(const Json &record, const std::function<Json(const Json &, const std::string &)> &map) {
  Json out = Json::object();
  if (!record.is_object()) return out;
  for (const auto &[key, value] : record.items()) out[key] = map(value, key);
  return out;
}

Json normalize(const Json &schema) {
  const Json normalized = normalizeNode(schema);
  if (!isRecord(normalized)) return Json::object();
  const Json mapped = mapValues(normalized, [](const Json &value, const std::string &key) {
    if ((key == "$defs" || key == "definitions") && isRecord(value)) {
      return mapValues(value, [&key](const Json &def, const std::string &name) {
        return cutLoops(def, "#/" + key + "/" + name, false);
      });
    }
    return value;
  });
  const Json result = cutLoops(mapped, "#", false);
  return isRecord(result) ? result : Json::object();
}

}  // namespace lazycode::ai::protocols::utils::gemini_json_schema
