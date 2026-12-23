#include "protocol/openapi.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "util/hash.hpp"

namespace lazycode::protocol {

namespace {

using Json = lazycode::schema::Json;

bool isDescription(const Json &member) {
  return member.is_object() && member.size() == 1 && member.contains("description") &&
         member["description"].is_string();
}

Json withoutDescription(const Json &schema) {
  Json rest = Json::object();
  if (schema.is_object()) {
    for (const auto &[key, value] : schema.items()) {
      if (key == "description" || key == "allOf") continue;
      rest[key] = value;
    }
  }
  Json allOf = Json::array();
  if (schema.is_object() && schema.contains("allOf") && schema["allOf"].is_array()) {
    for (const Json &member : schema["allOf"]) {
      if (!isDescription(member)) allOf.push_back(member);
    }
  }
  if (allOf.empty()) return rest;
  if (allOf.size() == 1 && rest.empty()) return allOf[0];
  rest["allOf"] = std::move(allOf);
  return rest;
}

std::optional<std::string> descriptionOf(const Json &schema) {
  if (!schema.is_object()) return std::nullopt;
  if (schema.contains("allOf") && schema["allOf"].is_array()) {
    for (const Json &member : schema["allOf"]) {
      if (isDescription(member)) return member["description"].get<std::string>();
    }
  }
  if (schema.contains("description") && schema["description"].is_string()) {
    return schema["description"].get<std::string>();
  }
  return std::nullopt;
}

}  // namespace

Json liftParameterDescriptions(Json document) {
  if (!document.is_object() || !document.contains("paths") || !document["paths"].is_object()) return document;
  for (auto &[path, operations] : document["paths"].items()) {
    if (!operations.is_object()) continue;
    for (auto &[method, operation] : operations.items()) {
      if (!operation.is_object() || !operation.contains("parameters") || !operation["parameters"].is_array()) {
        continue;
      }
      for (Json &parameter : operation["parameters"]) {
        if (!parameter.is_object()) continue;
        if (!parameter.contains("schema") || parameter.contains("description")) continue;
        const Json &schema = parameter["schema"];
        const std::optional<std::string> description = descriptionOf(schema);
        if (!description) continue;
        parameter["description"] = *description;
        parameter["schema"] = withoutDescription(schema);
      }
    }
  }
  return document;
}


namespace {

using Json = lazycode::schema::Json;

constexpr std::string_view SCHEMA_PREFIX = "#/components/schemas/";

std::optional<std::string> refName(const Json &value) {
  if (!value.is_string()) return std::nullopt;
  const std::string text = value.get<std::string>();
  if (!text.starts_with(SCHEMA_PREFIX)) return std::nullopt;
  return text.substr(SCHEMA_PREFIX.size());
}

Json renameRefs(const Json &node, const std::function<std::string(const std::string &)> &rename) {
  if (node.is_array()) {
    Json out = Json::array();
    for (const Json &item : node) out.push_back(renameRefs(item, rename));
    return out;
  }
  if (!node.is_object()) return node;
  Json out = Json::object();
  for (const auto &[key, value] : node.items()) {
    const std::optional<std::string> name = key == "$ref" ? refName(value) : std::nullopt;
    out[key] = name ? Json(std::string(SCHEMA_PREFIX) + rename(*name)) : renameRefs(value, rename);
  }
  return out;
}

// Sorted keys, with references to `inline` components replaced by their
// canonical content.
Json canonical(const Json &node, const std::map<std::string, Json> &inlineSchemas,
               const std::set<std::string> &seen) {
  if (node.is_array()) {
    Json out = Json::array();
    for (const Json &item : node) out.push_back(canonical(item, inlineSchemas, seen));
    return out;
  }
  if (!node.is_object()) return node;
  std::vector<std::pair<std::string, const Json *>> entries;
  for (const auto &[key, value] : node.items()) entries.emplace_back(key, &value);
  std::sort(entries.begin(), entries.end(),
            [](const auto &left, const auto &right) { return left.first < right.first; });
  Json out = Json::object();
  for (const auto &[key, value] : entries) {
    const std::optional<std::string> name = key == "$ref" ? refName(*value) : std::nullopt;
    if (!name || !inlineSchemas.contains(*name)) {
      out[key] = canonical(*value, inlineSchemas, seen);
      continue;
    }
    if (seen.contains(*name)) throw std::runtime_error("Recursive anonymous OpenAPI component: " + *name);
    std::set<std::string> next = seen;
    next.insert(*name);
    out[key] = canonical(inlineSchemas.at(*name), inlineSchemas, next);
  }
  return out;
}

std::string shape(const Json &node) {
  static const std::map<std::string, Json> none;
  return canonical(node, none, {}).dump();
}

std::string shape(const Json &node, const std::map<std::string, Json> &inlineSchemas) {
  return canonical(node, inlineSchemas, {}).dump();
}

std::string stripDigits(std::string name) {
  while (!name.empty() && std::isdigit(static_cast<unsigned char>(name.back())) != 0) name.pop_back();
  return name;
}

std::string stripUnderscoreDigits(std::string name) {
  std::string stripped = stripDigits(std::move(name));
  if (!stripped.empty() && stripped.back() == '_') stripped.pop_back();
  return stripped;
}

std::optional<std::string> copyOriginal(const std::string &name) {
  const size_t underscore = name.find_last_of('_');
  if (underscore == std::string::npos || underscore == 0 || underscore + 1 >= name.size()) return std::nullopt;
  for (size_t index = underscore + 1; index < name.size(); index++) {
    if (std::isdigit(static_cast<unsigned char>(name[index])) == 0) return std::nullopt;
  }
  return name.substr(0, underscore);
}

// Fold a copy into its original only when the two are deeply equal, treating a
// reference to a copy as a reference to its original while that copy folds.
Json collapseCopies(Json document) {
  Json &schemas = document["components"]["schemas"];
  std::map<std::string, std::string> copies;
  for (const auto &[name, schema] : schemas.items()) {
    const std::optional<std::string> original = copyOriginal(name);
    if (original && schemas.contains(*original)) copies[name] = *original;
  }
  const std::function<std::string(const std::string &)> resolve = [&copies, &resolve](const std::string &name) -> std::string {
    const auto found = copies.find(name);
    return found == copies.end() ? name : resolve(found->second);
  };
  const std::function<std::string(const std::string &)> folded = [&schemas, &resolve](const std::string &name) {
    return shape(renameRefs(schemas.at(name), resolve));
  };
  bool changed = true;
  while (changed) {
    changed = false;
    std::vector<std::string> settled;
    for (const auto &[copy, original] : copies) {
      if (folded(copy) == folded(original)) continue;
      settled.push_back(copy);
    }
    for (const std::string &copy : settled) {
      copies.erase(copy);
      changed = true;
    }
  }
  if (copies.empty()) return document;
  Json result = renameRefs(document, resolve);
  Json kept = Json::object();
  for (const auto &[name, schema] : result["components"]["schemas"].items()) {
    if (!copies.contains(name)) kept[name] = schema;
  }
  result["components"]["schemas"] = std::move(kept);
  return result;
}

}  // namespace

Json stabilizeOpenApi(Json source) {
  if (!source.is_object() || !source.contains("components") || !source["components"].is_object() ||
      !source["components"].contains("schemas") || !source["components"]["schemas"].is_object()) {
    throw std::runtime_error("OpenAPI document has no components.schemas");
  }
  Json &schemas = source["components"]["schemas"];
  // Only a family whose root component exists marks its numbered members as
  // anonymous; an authored name such as Union_2 alone is kept.
  std::vector<std::string> families;
  for (const char *name : {"Union_", "Objects_", "Arrays_"}) {
    if (schemas.contains(name)) families.push_back(name);
  }
  std::set<std::string> encoded;
  for (const auto &[name, schema] : schemas.items()) {
    const std::string stripped = stripUnderscoreDigits(name);
    if (stripped != name) {
      const std::string digits = name.substr(stripped.size());
      if (digits.front() == '_' && digits.size() > 1 && stripped.ends_with("Encoded")) encoded.insert(stripped);
    }
  }
  std::map<std::string, Json> anonymous;
  for (const auto &[name, schema] : schemas.items()) {
    const std::string familyRoot = stripDigits(name);
    const bool family = std::find(families.begin(), families.end(), familyRoot) != families.end();
    if (family || encoded.contains(stripUnderscoreDigits(name))) anonymous[name] = schema;
  }
  std::map<std::string, std::string> renames;
  for (const auto &[name, schema] : anonymous) {
    const std::string digest = lazycode::util::hash::sha256(shape(schema, anonymous)).substr(0, 12);
    renames[name] = stripUnderscoreDigits(name) + "_" + digest;
  }
  const auto rename = [&renames](const std::string &name) {
    const auto found = renames.find(name);
    return found == renames.end() ? name : found->second;
  };
  Json result = renameRefs(source, rename);
  std::map<std::string, Json> stable;
  for (const auto &[name, schema] : result["components"]["schemas"].items()) {
    const std::string target = rename(name);
    const auto previous = stable.find(target);
    if (previous != stable.end() && shape(previous->second) != shape(schema)) {
      throw std::runtime_error("Content-addressed OpenAPI component collision: " + target);
    }
    stable[target] = schema;
  }
  result["components"]["schemas"] = Json(stable);
  return collapseCopies(result);
}

}  // namespace lazycode::protocol
