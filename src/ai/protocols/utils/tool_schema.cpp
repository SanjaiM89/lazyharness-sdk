#include "ai/protocols/utils/tool_schema.hpp"

#include <algorithm>
#include <cctype>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "ai/api_internal.hpp"
#include "ai/protocols/utils/gemini_json_schema.hpp"
#include "ai/route/wire.hpp"

namespace lazycode::ai::protocols::utils::tool_schema_projection {

namespace {

namespace gemini_json_schema = lazycode::ai::protocols::utils::gemini_json_schema;

bool isRecord(const Json &value) { return value.is_object(); }

// JS `typeof` for a JSON value, with arrays named as such by enumType.
std::string jsTypeOf(const Json &value) {
  if (value.is_null()) return "null";
  if (value.is_boolean()) return "boolean";
  if (value.is_number()) return "number";
  if (value.is_string()) return "string";
  if (value.is_array()) return "array";
  return "object";
}

// Moonshot rejects an `enum` without a sibling `type`. Its `type` may be one
// type, or one type plus "null".
std::optional<Json> enumType(const Json &values) {
  std::vector<std::string> types;
  for (const auto &value : values) {
    const std::string type = jsTypeOf(value);
    if (std::find(types.begin(), types.end(), type) == types.end()) types.push_back(type);
  }
  if (types.size() == 1) return Json(types[0]);
  if (types.size() == 2 &&
      std::find(types.begin(), types.end(), "null") != types.end()) {
    Json out = Json::array();
    for (const auto &type : types)
      if (type != "null") out.push_back(type);
    out.push_back("null");
    return out;
  }
  return std::nullopt;
}

Json moonshotNode(const Json &schema);

Json tupleItemsSchema(const Json &items) {
  Json projected = Json::array();
  for (const auto &item : items) projected.push_back(moonshotNode(item));
  if (projected.empty()) return Json::object();
  if (projected.size() == 1) return projected[0];
  Json out = Json::object();
  out["anyOf"] = std::move(projected);
  return out;
}

Json mapValues(const Json &record, const std::function<Json(const Json &)> &map) {
  Json out = Json::object();
  for (const auto &[key, value] : record.items()) out[key] = map(value);
  return out;
}

Json moonshotNode(const Json &schema) {
  if (schema.is_array()) {
    Json out = Json::array();
    for (const auto &item : schema) out.push_back(moonshotNode(item));
    return out;
  }
  if (!isRecord(schema)) return schema;
  if (schema.contains("$ref") && schema["$ref"].is_string()) {
    Json out = Json::object();
    out["$ref"] = schema["$ref"];
    return out;
  }
  std::optional<Json> type;
  if (!schema.contains("type") && schema.contains("enum") && schema["enum"].is_array())
    type = enumType(schema["enum"]);

  Json out = Json::object();
  if (type) out["type"] = *type;
  for (const auto &[key, value] : schema.items()) {
    if (gemini_json_schema::VALUES.count(key) != 0) {
      out[key] = value;
      continue;
    }
    if (gemini_json_schema::SCHEMA_MAPS.count(key) != 0 && isRecord(value)) {
      out[key] = mapValues(value, moonshotNode);
      continue;
    }
    if (key == "items") {
      if (schema.contains("prefixItems") && schema["prefixItems"].is_array()) continue;
      if (value.is_array()) {
        out[key] = tupleItemsSchema(value);
        continue;
      }
    }
    if (key == "prefixItems") {
      if (!value.is_array()) {
        if (!schema.contains("items")) out["items"] = Json::object();
        continue;
      }
      Json all = value;
      if (schema.contains("items")) {
        if (isRecord(schema["items"]))
          all.push_back(schema["items"]);
        else if (schema["items"].is_array())
          for (const auto &item : schema["items"]) all.push_back(item);
      }
      out["items"] = tupleItemsSchema(all);
      continue;
    }
    if (key == "unevaluatedItems") continue;
    out[key] = moonshotNode(value);
  }
  return out;
}

// Tool arguments are always a JSON object, and most providers reject a tool
// schema whose root does not declare `type: "object"`, such as `{}` or a bare
// `properties` map. An object root makes Effect's empty-struct markers
// redundant: `{ not: { type: "null" } }`, and `anyOf` object or array from
// older releases. Both are dropped so the root is a plain object schema.
Json objectRoot(const Json &schema) {
  if ((!schema.contains("type") || schema["type"] == "object") && schema.contains("not") &&
      isRecord(schema["not"]) && schema["not"].contains("type") && schema["not"]["type"] == "null" &&
      schema["not"].size() == 1) {
    Json out = Json::object();
    out["type"] = "object";
    for (const auto &[key, value] : schema.items())
      if (key != "not") out[key] = value;
    return out;
  }
  if (schema.contains("type")) return schema;
  if (schema.contains("anyOf") && schema["anyOf"].is_array()) {
    for (const auto &branch : schema["anyOf"]) {
      if (isRecord(branch) && branch.contains("type") && branch["type"] == "object" && branch.size() == 1) {
        Json out = Json::object();
        out["type"] = "object";
        for (const auto &[key, value] : schema.items())
          if (key != "anyOf") out[key] = value;
        return out;
      }
    }
  }
  Json out = Json::object();
  out["type"] = "object";
  for (const auto &[key, value] : schema.items()) out[key] = value;
  return out;
}

std::optional<schema::LanguageModelSanitizerCompatibility> modelNameSanitizer(const std::string &id) {
  std::string lower = id;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (lower.find("gemini") != std::string::npos) return schema::LanguageModelSanitizerCompatibility::gemini;
  if (lower.find("kimi") != std::string::npos) return schema::LanguageModelSanitizerCompatibility::moonshot;
  return std::nullopt;
}

Json modelCompatibility(const Json &schema, const model::Model &model) {
  const Json root = objectRoot(schema);
  const auto wire = api_internal::httpApi(model);
  const std::optional<schema::LanguageModelCompatibility> compatibility =
      model.language ? model.language->compatibility : std::nullopt;

  std::optional<schema::LanguageModelSanitizerCompatibility> selected;
  if (compatibility && compatibility->sanitizer)
    selected = compatibility->sanitizer;
  else if (!wire)
    selected = schema::LanguageModelSanitizerCompatibility::none;
  else if (wire->protocol.sanitizer)
    selected = wire->protocol.sanitizer;
  else
    selected = modelNameSanitizer(model.id);

  if (!selected) return root;
  switch (*selected) {
    case schema::LanguageModelSanitizerCompatibility::gemini:
      return gemini(root);
    case schema::LanguageModelSanitizerCompatibility::moonshot:
      return moonshot(root);
    case schema::LanguageModelSanitizerCompatibility::none:
      return root;
  }
  return root;
}

}  // namespace

Json gemini(const Json &schema) { return gemini_json_schema::normalize(schema); }

Json moonshot(const Json &schema) {
  const Json projected = moonshotNode(schema);
  return isRecord(projected) ? projected : Json::object();
}

std::vector<schema::ToolEntry> tools(const std::vector<schema::ToolEntry> &entries,
                                    const model::Model &model) {
  std::vector<schema::ToolEntry> out;
  out.reserve(entries.size());
  for (const auto &entry : entries) {
    if (const auto *definition = std::get_if<schema::ToolDefinition>(&entry)) {
      schema::ToolDefinition next = *definition;
      next.inputSchema = modelCompatibility(definition->inputSchema, model);
      out.push_back(std::move(next));
      continue;
    }
    const auto &space = std::get<std::shared_ptr<schema::ToolNamespace>>(entry);
    auto next = std::make_shared<schema::ToolNamespace>(*space);
    next->tools = tools(space->tools, model);
    out.push_back(std::move(next));
  }
  return out;
}

}  // namespace lazycode::ai::protocols::utils::tool_schema_projection
