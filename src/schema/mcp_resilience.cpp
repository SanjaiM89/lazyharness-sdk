#include "schema/mcp_resilience.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "util/canonical_json.hpp"
#include "util/hash.hpp"

namespace lazycode::schema::mcp_resilience {
namespace {

constexpr double BACKOFF_MS = 1'000;
constexpr double MAX_BACKOFF_MS = 10'000;
constexpr double COLD_START_BACKOFF_MS = 2'000;
constexpr int COLD_START_RETRIES = 6;

Json nonEmpty(const std::optional<std::map<std::string, std::string>> &map) {
  if (!map || map->empty()) return nullptr;
  Json out = Json::object();
  for (const auto &[key, value] : *map) out[key] = value;
  return out;
}

bool isObject(const Json &value) { return value.is_object(); }

bool hasObjectField(const Json &object, const char *key, std::optional<Json> &field) {
  if (!object.contains(key)) return true;
  if (!object.at(key).is_object()) return false;
  field = object.at(key);
  return true;
}

std::optional<SavedTool> decodeTool(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  const auto name = value.find("name");
  if (name == value.end() || !name->is_string()) return std::nullopt;

  SavedTool tool;
  tool.name = name->get<std::string>();
  if (value.contains("title")) {
    if (!value.at("title").is_string()) return std::nullopt;
    tool.title = value.at("title").get<std::string>();
  }
  if (value.contains("description")) {
    if (!value.at("description").is_string()) return std::nullopt;
    tool.description = value.at("description").get<std::string>();
  }
  if (!value.contains("inputSchema") || !value.at("inputSchema").is_object()) return std::nullopt;
  const Json &schema = value.at("inputSchema");
  const auto type = schema.find("type");
  if (type == schema.end() || !type->is_string() || type->get<std::string>() != "object") return std::nullopt;
  if (schema.contains("properties") && !schema.at("properties").is_object()) return std::nullopt;
  if (schema.contains("required")) {
    const Json &required = schema.at("required");
    if (!required.is_array()) return std::nullopt;
    for (const auto &item : required) {
      if (!item.is_string()) return std::nullopt;
    }
  }
  tool.inputSchema = schema;
  if (!hasObjectField(value, "outputSchema", tool.outputSchema)) return std::nullopt;
  if (!hasObjectField(value, "annotations", tool.annotations)) return std::nullopt;
  if (!hasObjectField(value, "execution", tool.execution)) return std::nullopt;
  if (!hasObjectField(value, "_meta", tool.meta)) return std::nullopt;
  return tool;
}

Json encodeTool(const SavedTool &tool) {
  Json out = Json::object();
  out["name"] = tool.name;
  if (tool.title) out["title"] = *tool.title;
  if (tool.description) out["description"] = *tool.description;
  out["inputSchema"] = tool.inputSchema;
  if (tool.outputSchema) out["outputSchema"] = *tool.outputSchema;
  if (tool.annotations) out["annotations"] = *tool.annotations;
  if (tool.execution) out["execution"] = *tool.execution;
  if (tool.meta) out["_meta"] = *tool.meta;
  return out;
}

}  // namespace

Retry nextRetry(const std::optional<Retry> &previous, double now) {
  const int failures = (previous ? previous->failures : 0) + 1;
  const double delay = std::min(BACKOFF_MS * std::pow(2.0, failures - 1), MAX_BACKOFF_MS);
  return Retry{.failures = failures, .retryAt = now + delay};
}

std::optional<Retry> nextColdStartRetry(const std::optional<Retry> &previous, double now) {
  const int failures = (previous ? previous->failures : 0) + 1;
  if (failures > COLD_START_RETRIES) return std::nullopt;
  return Retry{.failures = failures,
               .retryAt = now + COLD_START_BACKOFF_MS * std::pow(4.0, failures - 1)};
}

std::string savedKey(const SavedKeyInput &input) {
  Json object = Json::object();
  object["workspaceID"] = input.workspaceID ? Json(*input.workspaceID) : Json(nullptr);
  if (const auto *remote = std::get_if<mcp::RemoteConfig>(&input.config)) {
    object["type"] = "remote";
    object["url"] = remote->url;
    object["credential"] = input.credential ? Json(*input.credential) : Json(nullptr);
    object["headers"] = nonEmpty(remote->headers);
    object["codemode"] = remote->codemode.value_or(true);
    // Transport and enablement settings do not change which tools a server lists.
    object["timeout"] = nullptr;
    object["protocol"] = nullptr;
    object["oauth"] = nullptr;
    object["disabled"] = nullptr;
    object["pool"] = nullptr;
    // Servers that use an identity save no listing, so the key leaves it out.
  } else {
    const auto &local = std::get<mcp::LocalConfig>(input.config);
    object["type"] = "local";
    object["command"] = local.command;
    object["cwd"] = input.cwd ? Json(*input.cwd) : Json(nullptr);
    object["environment"] = nonEmpty(local.environment);
    object["timeout"] = nullptr;
    object["protocol"] = nullptr;
    object["disabled"] = nullptr;
    object["pool"] = nullptr;
    object["codemode"] = nullptr;
  }
  return std::string(SAVED_PREFIX) + util::hash::sha256(util::canonicalJson(object));
}

std::optional<Saved> decodeSaved(const Json &value) {
  if (!isObject(value)) return std::nullopt;
  const auto updated = value.find("updated");
  if (updated == value.end() || !updated->is_number()) return std::nullopt;
  Saved out;
  out.updated = updated->get<double>();
  if (value.contains("instructions")) {
    if (!value.at("instructions").is_string()) return std::nullopt;
    out.instructions = value.at("instructions").get<std::string>();
  }
  if (value.contains("skills")) {
    if (!value.at("skills").is_array()) return std::nullopt;
    out.skills = value.at("skills").get<std::vector<Json>>();
  }
  const auto tools = value.find("tools");
  if (tools == value.end() || !tools->is_array()) return std::nullopt;
  for (const auto &item : *tools) {
    auto tool = decodeTool(item);
    if (!tool) return std::nullopt;
    out.tools.push_back(std::move(*tool));
  }
  return out;
}

Json encodeSaved(const Saved &value) {
  Json out = Json::object();
  out["updated"] = value.updated;
  if (value.instructions) out["instructions"] = *value.instructions;
  out["skills"] = value.skills;
  Json tools = Json::array();
  for (const auto &tool : value.tools) tools.push_back(encodeTool(tool));
  out["tools"] = std::move(tools);
  return out;
}

}  // namespace lazycode::schema::mcp_resilience
