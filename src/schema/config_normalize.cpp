#include "schema/config_normalize.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "schema/agent.hpp"
#include "schema/config.hpp"
#include "schema/config/agent.hpp"
#include "schema/config/command.hpp"
#include "schema/config/compaction.hpp"
#include "schema/config/experimental.hpp"
#include "schema/config/formatter.hpp"
#include "schema/config/identity.hpp"
#include "schema/config/lsp.hpp"
#include "schema/config/mcp.hpp"
#include "schema/config/media.hpp"
#include "schema/config/model.hpp"
#include "schema/config/plugin.hpp"
#include "schema/config/policy.hpp"
#include "schema/config/provider.hpp"
#include "schema/config/reference.hpp"
#include "schema/config/tool_output.hpp"
#include "schema/config/warming.hpp"
#include "schema/config/watcher.hpp"
#include "schema/config/websearch.hpp"
#include "schema/config/worktree.hpp"
#include "schema/mcp.hpp"
#include "schema/permission.hpp"
#include "schema/v1/config_agent.hpp"
#include "schema/v1/config_command.hpp"
#include "schema/v1/config_mcp.hpp"
#include "schema/v1/config_migrate.hpp"
#include "schema/v1/config_permission.hpp"
#include "schema/v1/config_plugin.hpp"
#include "schema/v1/config_provider.hpp"

namespace lazycode::schema::config_normalize {

std::string_view toString(DiagnosticKind value) {
  switch (value) {
    case DiagnosticKind::conflict: return "conflict";
    case DiagnosticKind::invalid: return "invalid";
    case DiagnosticKind::removed: return "removed";
    case DiagnosticKind::unsupported: return "unsupported";
  }
  return "invalid";
}

}  // namespace lazycode::schema::config_normalize

namespace lazycode::schema {
namespace cn = config_normalize;
namespace cmg = config_migrate_v1;

namespace {

using OrderedJson = cn::OrderedJson;
using Path = std::vector<std::string>;
using Diagnostics = std::vector<cn::Diagnostic>;
using cn::DiagnosticKind;

constexpr std::string_view conflictMessage = "retained native value over legacy value";
constexpr std::string_view invalidMessage = "skipped malformed recognized value";
constexpr std::string_view unsupportedMessage = "omitted unsupported legacy setting";

Path childPath(Path path, const std::string &key) {
  path.push_back(key);
  return path;
}

Json toJson(const OrderedJson &value) { return Json(value); }

OrderedJson toOrdered(const Json &value) { return OrderedJson(value); }

bool equalJson(const OrderedJson &left, const OrderedJson &right) { return Json(left) == Json(right); }

void pushInvalid(const Path &path, Diagnostics &diagnostics) {
  diagnostics.push_back(cn::Diagnostic{DiagnosticKind::invalid, path, std::string(invalidMessage)});
}

void pushConflict(const Path &path, Diagnostics &diagnostics) {
  diagnostics.push_back(cn::Diagnostic{DiagnosticKind::conflict, path, std::string(conflictMessage)});
}

void pushUnsupported(const Path &path, std::string message, Diagnostics &diagnostics) {
  diagnostics.push_back(cn::Diagnostic{DiagnosticKind::unsupported, path, std::move(message)});
}

const OrderedJson *ownPtr(const OrderedJson &object, const std::string &key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  if (found == object.end()) return nullptr;
  return &*found;
}

template <class T>
std::optional<T> decodeValueAt(const OrderedJson &value, const Path &path, Diagnostics &diagnostics) {
  try {
    return decodeValue<T>(toJson(value));
  } catch (const std::exception &) {
    pushInvalid(path, diagnostics);
    return std::nullopt;
  }
}

template <class T>
std::optional<OrderedJson> encodeCanonicalAt(const T &value, const Path &path, Diagnostics &diagnostics) {
  try {
    return toOrdered(encodeValue<T>(value));
  } catch (const std::exception &) {
    pushInvalid(path, diagnostics);
    return std::nullopt;
  }
}

template <class T>
std::optional<OrderedJson> decodeEncodedAt(const OrderedJson &value, const Path &path, Diagnostics &diagnostics) {
  try {
    const T decoded = decodeValue<T>(toJson(value));
    return toOrdered(encodeValue<T>(decoded));
  } catch (const std::exception &) {
    pushInvalid(path, diagnostics);
    return std::nullopt;
  }
}

std::optional<OrderedJson> decodeNonNegativeIntAt(const OrderedJson &value, const Path &path,
                                                  Diagnostics &diagnostics) {
  try {
    const int64_t number = decodeValue<int64_t>(toJson(value));
    if (number < 0) {
      pushInvalid(path, diagnostics);
      return std::nullopt;
    }
    return toOrdered(Json(number));
  } catch (const std::exception &) {
    pushInvalid(path, diagnostics);
    return std::nullopt;
  }
}

std::optional<OrderedJson> decodePositiveIntAt(const OrderedJson &value, const Path &path,
                                               Diagnostics &diagnostics) {
  try {
    const int64_t number = decodeValue<int64_t>(toJson(value));
    if (number <= 0) {
      pushInvalid(path, diagnostics);
      return std::nullopt;
    }
    return toOrdered(Json(number));
  } catch (const std::exception &) {
    pushInvalid(path, diagnostics);
    return std::nullopt;
  }
}

OrderedJson arrayOf(const std::vector<OrderedJson> &values) {
  OrderedJson out = OrderedJson::array();
  for (const auto &value : values) out.push_back(value);
  return out;
}

template <class Decode>
OrderedJson decodeMap(const OrderedJson *value, const Path &path, Diagnostics &diagnostics, Decode decode) {
  OrderedJson out = OrderedJson::object();
  if (value == nullptr) return out;
  if (!value->is_object()) {
    pushInvalid(path, diagnostics);
    return out;
  }
  for (const auto &[name, raw] : value->items()) {
    auto decoded = decode(raw, childPath(path, name), diagnostics);
    if (decoded) out[name] = std::move(*decoded);
  }
  return out;
}

template <class Decode>
std::vector<OrderedJson> decodeList(const OrderedJson *value, const Path &path, Diagnostics &diagnostics,
                                    Decode decode) {
  std::vector<OrderedJson> out;
  if (value == nullptr) return out;
  if (!value->is_array()) {
    pushInvalid(path, diagnostics);
    return out;
  }
  for (size_t index = 0; index < value->size(); index++) {
    auto decoded = decode((*value)[index], childPath(path, std::to_string(index)), diagnostics);
    if (decoded) out.push_back(std::move(*decoded));
  }
  return out;
}

std::vector<OrderedJson> decodeEncodedStringList(const OrderedJson *value, const Path &path,
                                                 Diagnostics &diagnostics) {
  return decodeList(value, path, diagnostics, [](const OrderedJson &raw, const Path &itemPath,
                                                 Diagnostics &diag) -> std::optional<OrderedJson> {
    return decodeEncodedAt<std::string>(raw, itemPath, diag);
  });
}

OrderedJson mergeMaps(const OrderedJson &legacy, const OrderedJson &native, const Path &path,
                      Diagnostics &diagnostics) {
  OrderedJson result = legacy;
  for (const auto &[name, value] : native.items()) {
    if (result.contains(name) && !equalJson(result.at(name), value)) pushConflict(childPath(path, name), diagnostics);
    result[name] = value;
  }
  return result;
}

void mergeMap(OrderedJson &target, const std::string &key, const OrderedJson &legacy, const OrderedJson &native,
              bool present, Diagnostics &diagnostics) {
  OrderedJson merged = mergeMaps(legacy, native, Path{key}, diagnostics);
  if (present) target[key] = std::move(merged);
}

void overlay(OrderedJson &target, const std::string &key, const OrderedJson &value, const Path &path,
             Diagnostics &diagnostics) {
  if (target.contains(key) && !equalJson(target.at(key), value)) pushConflict(path, diagnostics);
  target[key] = value;
}

std::optional<OrderedJson> prefer(const std::optional<OrderedJson> &legacy, const std::optional<OrderedJson> &native,
                                  const Path &path, Diagnostics &diagnostics) {
  if (!native) return legacy;
  if (legacy && !equalJson(*legacy, *native)) pushConflict(path, diagnostics);
  return native;
}

void unsupportedIfPresent(const OrderedJson &value, const std::string &key, const Path &path,
                          Diagnostics &diagnostics) {
  if (!value.is_object() || !value.contains(key)) return;
  pushUnsupported(path, std::string(unsupportedMessage), diagnostics);
}

bool isPlainRecord(const OrderedJson &value) { return value.is_object(); }

bool isEnabledOnlyMcp(const OrderedJson &value) {
  if (!value.is_object() || value.contains("type")) return false;
  const auto enabled = value.find("enabled");
  return enabled != value.end() && enabled->is_boolean();
}

bool isDirectLegacyMcp(const OrderedJson &value) {
  if (!value.is_object()) return false;
  const auto type = value.find("type");
  if (type == value.end() || !type->is_string()) return false;
  const std::string text = type->get<std::string>();
  return text == "local" || text == "remote";
}

OrderedJson renameTools(const OrderedJson &rules) {
  if (!rules.is_array()) return rules;
  OrderedJson out = OrderedJson::array();
  for (const auto &rule : rules) {
    if (rule.is_object() && rule.contains("action") && rule.at("action").is_string()) {
      OrderedJson copy = rule;
      copy["action"] = cmg::renamedTool(rule.at("action").get<std::string>());
      out.push_back(std::move(copy));
    } else {
      out.push_back(rule);
    }
  }
  return out;
}

std::optional<config_agent_v1::Info> decodeLegacyAgent(const OrderedJson &raw, const Path &path,
                                                          Diagnostics &diagnostics) {
  try {
    return config_agent_v1::decode(raw);
  } catch (const std::exception &) {
    pushInvalid(path, diagnostics);
    return std::nullopt;
  }
}

std::optional<OrderedJson> canonicalAgent(const config_agent_v1::Info &info, const Path &path,
                                          Diagnostics &diagnostics) {
  try {
    return encodeCanonicalAt<config::agent::Info>(cmg::migrateAgent(info), path, diagnostics);
  } catch (const std::exception &) {
    pushInvalid(path, diagnostics);
    return std::nullopt;
  }
}

std::optional<OrderedJson> canonicalCommand(const config_command_v1::Info &info, const Path &path,
                                            Diagnostics &diagnostics) {
  try {
    return encodeCanonicalAt<config::command::Info>(cmg::migrateCommand(info), path, diagnostics);
  } catch (const std::exception &) {
    pushInvalid(path, diagnostics);
    return std::nullopt;
  }
}

void diagnoseSelection(const OrderedJson &value, const Path &path, Diagnostics &diagnostics) {
  const OrderedJson *model = ownPtr(value, "model");
  const bool modelValid = model != nullptr && model->is_string() &&
                          cmg::modelSelection(model->get<std::string>()).has_value();
  if (model != nullptr && model->is_string() && !modelValid) {
    pushUnsupported(childPath(path, "model"), "omitted unsupported legacy model reference", diagnostics);
  }
  const OrderedJson *variant = ownPtr(value, "variant");
  if (variant != nullptr && variant->is_string()) {
    const std::string text = variant->get<std::string>();
    if (!modelValid || text.empty() || text.find('#') != std::string::npos) {
      pushUnsupported(childPath(path, "variant"), "omitted unsupported legacy model variant", diagnostics);
    }
  }
}

void diagnoseSelectionMap(const OrderedJson *value, const Path &path, Diagnostics &diagnostics) {
  if (value == nullptr || !value->is_object()) return;
  for (const auto &[name, entry] : value->items()) {
    if (entry.is_object()) diagnoseSelection(entry, childPath(path, name), diagnostics);
  }
}

void diagnoseAgentUnsupported(const OrderedJson *value, const Path &path, Diagnostics &diagnostics) {
  if (value == nullptr || !value->is_object()) return;
  for (const auto &[name, agent] : value->items()) {
    if (!agent.is_object()) continue;
    const Path entryPath = childPath(path, name);
    unsupportedIfPresent(agent, "name", childPath(entryPath, "name"), diagnostics);
    diagnoseSelection(agent, entryPath, diagnostics);
  }
}

void diagnoseProviderUnsupported(const OrderedJson *value, const Path &path, Diagnostics &diagnostics) {
  if (value == nullptr || !value->is_object()) return;
  static constexpr std::array<std::string_view, 3> unsupportedProvider = {"id", "whitelist", "blacklist"};
  for (const auto key : unsupportedProvider) {
    unsupportedIfPresent(*value, std::string(key), childPath(path, std::string(key)), diagnostics);
  }
  const OrderedJson *models = ownPtr(*value, "models");
  if (models == nullptr || !models->is_object()) return;
  static constexpr std::array<std::string_view, 5> unsupportedModel = {"release_date", "attachment", "reasoning",
                                                                       "temperature", "experimental"};
  for (const auto &[name, model] : models->items()) {
    if (!model.is_object()) continue;
    const Path modelPath = childPath(childPath(path, "models"), name);
    for (const auto key : unsupportedModel) {
      unsupportedIfPresent(model, std::string(key), childPath(modelPath, std::string(key)), diagnostics);
    }
    const OrderedJson *status = ownPtr(model, "status");
    if (status != nullptr && !(status->is_string() && status->get<std::string>() == "deprecated")) {
      unsupportedIfPresent(model, "status", childPath(modelPath, "status"), diagnostics);
    }
    const OrderedJson *interleaved = ownPtr(model, "interleaved");
    if (interleaved != nullptr && interleaved->is_boolean()) {
      unsupportedIfPresent(model, "interleaved", childPath(modelPath, "interleaved"), diagnostics);
    }
  }
}

bool invalidProviderOverlays(const OrderedJson &value, const Path &path, Diagnostics &diagnostics) {
  if (!value.is_object()) return false;
  const OrderedJson *options = ownPtr(value, "options");
  if (options == nullptr || !options->is_object()) return false;
  bool headersInvalid = false;
  const OrderedJson *headers = ownPtr(*options, "headers");
  if (headers != nullptr) {
    if (!isPlainRecord(*headers)) {
      headersInvalid = true;
    } else {
      for (const auto &[name, item] : headers->items()) {
        (void)name;
        if (!item.is_string()) {
          headersInvalid = true;
          break;
        }
      }
    }
  }
  bool bodyInvalid = false;
  const OrderedJson *body = ownPtr(*options, "body");
  if (body != nullptr && !isPlainRecord(*body)) bodyInvalid = true;
  if (headersInvalid) pushInvalid(childPath(childPath(path, "options"), "headers"), diagnostics);
  if (bodyInvalid) pushInvalid(childPath(childPath(path, "options"), "body"), diagnostics);
  return headersInvalid || bodyInvalid;
}

OrderedJson migrateProviders(const OrderedJson *value, const Path &path, Diagnostics &diagnostics) {
  OrderedJson result = OrderedJson::object();
  if (value == nullptr) return result;
  if (!value->is_object()) {
    pushInvalid(path, diagnostics);
    return result;
  }
  struct Candidate {
    std::string name;
    std::string destination;
    OrderedJson provider;
  };
  std::vector<Candidate> candidates;
  for (const auto &[name, raw] : value->items()) {
    const Path entryPath = childPath(path, name);
    diagnoseProviderUnsupported(&raw, entryPath, diagnostics);
    if (invalidProviderOverlays(raw, entryPath, diagnostics)) continue;
    auto provider = decodeValueAt<config_provider_v1::Info>(raw, entryPath, diagnostics);
    if (!provider) continue;
    const std::string destination = cmg::providerID(name);
    try {
      const config::provider::Info migrated = cmg::migrateProvider(name, *provider);
      auto canonical = encodeCanonicalAt<config::provider::Info>(migrated, entryPath, diagnostics);
      if (!canonical) continue;
      candidates.push_back(Candidate{name, destination, std::move(*canonical)});
    } catch (const std::exception &) {
      pushInvalid(entryPath, diagnostics);
    }
  }
  std::vector<std::string> current;
  for (const auto &candidate : candidates) {
    if (candidate.name == candidate.destination) current.push_back(candidate.destination);
  }
  auto canonicalExists = [&current](const std::string &destination) {
    return std::find(current.begin(), current.end(), destination) != current.end();
  };
  for (const auto &candidate : candidates) {
    if (candidate.name != candidate.destination && canonicalExists(candidate.destination)) continue;
    result[candidate.destination] = candidate.provider;
  }
  return result;
}

std::vector<OrderedJson> migrateTools(const OrderedJson *value, Diagnostics &diagnostics) {
  std::vector<OrderedJson> out;
  if (value == nullptr) return out;
  if (!value->is_object()) {
    pushInvalid(Path{"tools"}, diagnostics);
    return out;
  }
  for (const auto &[action, raw] : value->items()) {
    auto enabled = decodeValueAt<bool>(raw, Path{"tools", action}, diagnostics);
    if (!enabled) continue;
    OrderedJson rule = OrderedJson::object();
    rule["action"] = cmg::normalizeAction(action);
    rule["resource"] = "*";
    rule["effect"] = *enabled ? "allow" : "deny";
    out.push_back(std::move(rule));
  }
  return out;
}

std::vector<OrderedJson> migratePermissions(const OrderedJson *value, Diagnostics &diagnostics) {
  std::vector<OrderedJson> out;
  if (value == nullptr) return out;
  if (value->is_string()) {
    auto effect = decodeValueAt<permission::Effect>(*value, Path{"permission"}, diagnostics);
    if (effect) {
      OrderedJson rule = OrderedJson::object();
      rule["action"] = "*";
      rule["resource"] = "*";
      rule["effect"] = std::string(permission::toString(*effect));
      out.push_back(std::move(rule));
    }
    return out;
  }
  if (!value->is_object()) {
    pushInvalid(Path{"permission"}, diagnostics);
    return out;
  }
  for (const auto &[action, raw] : value->items()) {
    if (raw.is_string()) {
      auto effect = decodeValueAt<permission::Effect>(raw, Path{"permission", action}, diagnostics);
      if (!effect) continue;
      OrderedJson rule = OrderedJson::object();
      rule["action"] = cmg::normalizeAction(action);
      rule["resource"] = "*";
      rule["effect"] = std::string(permission::toString(*effect));
      out.push_back(std::move(rule));
      continue;
    }
    if (!raw.is_object()) {
      pushInvalid(Path{"permission", action}, diagnostics);
      continue;
    }
    size_t index = 0;
    for (const auto &[resource, effectRaw] : raw.items()) {
      const Path effectPath{"permission", action, std::to_string(index)};
      index++;
      auto effect = decodeValueAt<permission::Effect>(effectRaw, effectPath, diagnostics);
      if (!effect) continue;
      OrderedJson rule = OrderedJson::object();
      rule["action"] = cmg::normalizeAction(action);
      rule["resource"] = resource;
      rule["effect"] = std::string(permission::toString(*effect));
      out.push_back(std::move(rule));
    }
  }
  return out;
}

OrderedJson camelCaseLegacyOAuth(const OrderedJson &value) {
  if (!value.is_object()) return value;
  const OrderedJson *oauth = ownPtr(value, "oauth");
  if (oauth == nullptr || !oauth->is_object()) return value;
  OrderedJson out = value;
  OrderedJson converted = OrderedJson::object();
  for (const auto &[key, field] : oauth->items()) {
    std::string name = key;
    if (key == "client_id") name = "clientId";
    else if (key == "client_secret") name = "clientSecret";
    else if (key == "callback_port") name = "callbackPort";
    else if (key == "redirect_uri") name = "redirectUri";
    if (name != key && oauth->contains(name)) name = key;
    converted[name] = field;
  }
  out["oauth"] = std::move(converted);
  return out;
}

OrderedJson expandServerTimeouts(const OrderedJson &value) {
  if (!value.is_object()) return value;
  OrderedJson out = OrderedJson::object();
  for (const auto &[name, server] : value.items()) {
    if (server.is_object() && server.contains("timeout") && server.at("timeout").is_number()) {
      OrderedJson copy = server;
      const OrderedJson rawTimeout = server.at("timeout");
      OrderedJson expanded = OrderedJson::object();
      expanded["startup"] = rawTimeout;
      expanded["catalog"] = rawTimeout;
      expanded["execution"] = rawTimeout;
      copy["timeout"] = std::move(expanded);
      out[name] = std::move(copy);
    } else {
      out[name] = server;
    }
  }
  return out;
}

void normalizeMcpTimeout(const OrderedJson &value, OrderedJson &timeout, const Path &path,
                         Diagnostics &diagnostics) {
  if (!value.is_object()) {
    pushInvalid(path, diagnostics);
    return;
  }
  static constexpr std::array<std::string_view, 3> keys = {"startup", "catalog", "execution"};
  bool recognized = false;
  for (const auto key : keys) {
    if (value.contains(key)) {
      recognized = true;
      break;
    }
  }
  if (!value.empty() && !recognized) {
    pushInvalid(path, diagnostics);
    return;
  }
  for (const auto key : keys) {
    const OrderedJson *field = ownPtr(value, std::string(key));
    if (field == nullptr) continue;
    const Path leafPath = childPath(path, std::string(key));
    auto leaf = decodePositiveIntAt(*field, leafPath, diagnostics);
    if (!leaf) continue;
    overlay(timeout, std::string(key), *leaf, leafPath, diagnostics);
  }
}

void normalizeSkills(const OrderedJson &input, OrderedJson &encoded, Diagnostics &diagnostics) {
  const OrderedJson *skills = ownPtr(input, "skills");
  if (skills == nullptr) return;
  if (skills->is_array()) {
    encoded["skills"] = arrayOf(decodeEncodedStringList(skills, Path{"skills"}, diagnostics));
    return;
  }
  if (!skills->is_object()) {
    pushInvalid(Path{"skills"}, diagnostics);
    return;
  }
  auto paths = decodeEncodedStringList(ownPtr(*skills, "paths"), Path{"skills", "paths"}, diagnostics);
  auto urls = decodeEncodedStringList(ownPtr(*skills, "urls"), Path{"skills", "urls"}, diagnostics);
  paths.insert(paths.end(), std::make_move_iterator(urls.begin()), std::make_move_iterator(urls.end()));
  encoded["skills"] = arrayOf(paths);
}

void normalizeMcp(const OrderedJson &input, OrderedJson &encoded, Diagnostics &diagnostics) {
  OrderedJson legacyServers = OrderedJson::object();
  OrderedJson nativeServers = OrderedJson::object();
  OrderedJson timeout = OrderedJson::object();

  const OrderedJson *experimental = ownPtr(input, "experimental");
  if (experimental != nullptr && experimental->is_object()) {
    const OrderedJson *mcpTimeout = ownPtr(*experimental, "mcp_timeout");
    if (mcpTimeout != nullptr) {
      auto value = decodePositiveIntAt(*mcpTimeout, Path{"experimental", "mcp_timeout"}, diagnostics);
      if (value) {
        timeout["catalog"] = *value;
        timeout["execution"] = *value;
      }
    }
  }

  const OrderedJson *mcp = ownPtr(input, "mcp");
  if (mcp != nullptr) {
    if (!mcp->is_object()) pushInvalid(Path{"mcp"}, diagnostics);
    if (mcp->is_object()) {
      for (const auto &[name, value] : mcp->items()) {
        const Path path{"mcp", name};
        if (isEnabledOnlyMcp(value)) {
          pushUnsupported(path, "omitted enabled-only legacy MCP entry", diagnostics);
          continue;
        }
        if (name == "servers" && !isDirectLegacyMcp(value)) {
          const OrderedJson expanded = expandServerTimeouts(value);
          OrderedJson decoded = decodeMap(
              &expanded, path, diagnostics,
              [](const OrderedJson &raw, const Path &itemPath,
                 Diagnostics &diag) -> std::optional<OrderedJson> {
                return decodeEncodedAt<config::mcp::Server>(raw, itemPath, diag);
              });
          for (const auto &[key, server] : decoded.items()) nativeServers[key] = server;
          continue;
        }
        if (name == "timeout" && !isDirectLegacyMcp(value)) {
          OrderedJson migrated;
          if (value.is_number()) {
            migrated = OrderedJson::object();
            migrated["startup"] = value;
            migrated["catalog"] = value;
            migrated["execution"] = value;
          } else {
            migrated = value;
          }
          normalizeMcpTimeout(migrated, timeout, path, diagnostics);
          continue;
        }
        const OrderedJson converted = camelCaseLegacyOAuth(value);
        auto server = decodeValueAt<config_mcp_v1::Info>(converted, path, diagnostics);
        if (!server) continue;
        try {
          const mcp::ServerConfig migrated = cmg::migrateMcp(*server);
          auto canonical = encodeCanonicalAt<mcp::ServerConfig>(migrated, path, diagnostics);
          if (canonical) legacyServers[name] = std::move(*canonical);
        } catch (const std::exception &) {
          pushInvalid(path, diagnostics);
        }
      }
    }
  }

  OrderedJson servers = mergeMaps(legacyServers, nativeServers, Path{"mcp", "servers"}, diagnostics);
  if (servers.empty() && timeout.empty()) {
    if (mcp != nullptr && mcp->is_object() && mcp->empty()) encoded["mcp"] = OrderedJson::object();
    return;
  }
  OrderedJson result = OrderedJson::object();
  if (!timeout.empty()) result["timeout"] = std::move(timeout);
  if (!servers.empty()) result["servers"] = std::move(servers);
  encoded["mcp"] = std::move(result);
}

void normalizeCompaction(const OrderedJson &input, OrderedJson &encoded, Diagnostics &diagnostics) {
  const OrderedJson *compaction = ownPtr(input, "compaction");
  if (compaction == nullptr) return;
  if (!compaction->is_object()) {
    pushInvalid(Path{"compaction"}, diagnostics);
    return;
  }
  unsupportedIfPresent(*compaction, "tail_turns", Path{"compaction", "tail_turns"}, diagnostics);
  unsupportedIfPresent(*compaction, "prune", Path{"compaction", "prune"}, diagnostics);
  OrderedJson result = OrderedJson::object();
  for (const std::string key : {"auto", "background"}) {
    const OrderedJson *value = ownPtr(*compaction, key);
    if (value == nullptr) continue;
    auto decoded = decodeEncodedAt<bool>(*value, Path{"compaction", key}, diagnostics);
    if (decoded) result[key] = *decoded;
  }
  std::optional<OrderedJson> legacyTokens;
  if (const OrderedJson *raw = ownPtr(*compaction, "preserve_recent_tokens")) {
    legacyTokens = decodeNonNegativeIntAt(*raw, Path{"compaction", "preserve_recent_tokens"}, diagnostics);
  }
  const OrderedJson *keep = ownPtr(*compaction, "keep");
  const OrderedJson *nativeKeep = keep != nullptr && keep->is_object() ? keep : nullptr;
  if (keep != nullptr && nativeKeep == nullptr) pushInvalid(Path{"compaction", "keep"}, diagnostics);
  std::optional<OrderedJson> nativeTokens;
  if (nativeKeep != nullptr) {
    if (const OrderedJson *raw = ownPtr(*nativeKeep, "tokens")) {
      nativeTokens = decodeNonNegativeIntAt(*raw, Path{"compaction", "keep", "tokens"}, diagnostics);
    }
  }
  auto tokens = prefer(legacyTokens, nativeTokens, Path{"compaction", "keep", "tokens"}, diagnostics);
  if (tokens) {
    OrderedJson keepOut = OrderedJson::object();
    keepOut["tokens"] = *tokens;
    result["keep"] = std::move(keepOut);
  }
  std::optional<OrderedJson> legacyBuffer;
  if (const OrderedJson *raw = ownPtr(*compaction, "reserved")) {
    legacyBuffer = decodeEncodedAt<config::compaction::Buffer>(*raw, Path{"compaction", "reserved"}, diagnostics);
  }
  std::optional<OrderedJson> nativeBuffer;
  if (const OrderedJson *raw = ownPtr(*compaction, "buffer")) {
    nativeBuffer = decodeEncodedAt<config::compaction::Buffer>(*raw, Path{"compaction", "buffer"}, diagnostics);
  }
  auto buffer = prefer(legacyBuffer, nativeBuffer, Path{"compaction", "buffer"}, diagnostics);
  if (buffer) result["buffer"] = *buffer;
  if (!result.empty() || compaction->empty()) encoded["compaction"] = std::move(result);
}

struct ProviderList {
  bool present = false;
  bool nonEmpty = false;
  std::vector<std::string> values;
};

ProviderList decodeProviderList(const OrderedJson &input, const std::string &key, Diagnostics &diagnostics) {
  const OrderedJson *value = ownPtr(input, key);
  if (value == nullptr) return ProviderList{};
  if (!value->is_array()) {
    pushInvalid(Path{key}, diagnostics);
    return ProviderList{true, true, {}};
  }
  auto decoded = decodeList(value, Path{key}, diagnostics,
                            [](const OrderedJson &raw, const Path &itemPath,
                               Diagnostics &diag) -> std::optional<OrderedJson> {
                              return decodeValueAt<std::string>(raw, itemPath, diag).has_value()
                                         ? std::optional<OrderedJson>(OrderedJson(raw))
                                         : std::nullopt;
                            });
  ProviderList out;
  out.present = true;
  out.nonEmpty = !value->empty();
  for (const auto &item : decoded) out.values.push_back(item.get<std::string>());
  return out;
}

OrderedJson providerRule(const std::string &resource, const std::string &effect) {
  OrderedJson rule = OrderedJson::object();
  rule["action"] = "provider.use";
  rule["resource"] = resource;
  rule["effect"] = effect;
  return rule;
}

void normalizePolicies(const OrderedJson &input, OrderedJson &encoded, Diagnostics &diagnostics) {
  std::vector<OrderedJson> generated;
  const ProviderList enabled = decodeProviderList(input, "enabled_providers", diagnostics);
  if (enabled.present && (!enabled.nonEmpty || !enabled.values.empty())) {
    generated.push_back(providerRule("*", "deny"));
    for (const auto &resource : enabled.values) {
      generated.push_back(providerRule(cmg::providerID(resource), "allow"));
    }
  }
  const ProviderList disabled = decodeProviderList(input, "disabled_providers", diagnostics);
  for (const auto &resource : disabled.values) {
    generated.push_back(providerRule(cmg::providerID(resource), "deny"));
  }
  const OrderedJson *experimentalInput = ownPtr(input, "experimental");
  std::vector<OrderedJson> experimentalPolicies;
  if (experimentalInput != nullptr && experimentalInput->is_object()) {
    experimentalPolicies = decodeList(
        ownPtr(*experimentalInput, "policies"), Path{"experimental", "policies"}, diagnostics,
        [](const OrderedJson &raw, const Path &itemPath, Diagnostics &diag) -> std::optional<OrderedJson> {
          return decodeEncodedAt<config::policy::Info>(raw, itemPath, diag);
        });
  }
  auto nativePolicies = decodeList(
      ownPtr(input, "policies"), Path{"policies"}, diagnostics,
      [](const OrderedJson &raw, const Path &itemPath, Diagnostics &diag) -> std::optional<OrderedJson> {
        return decodeEncodedAt<config::policy::Info>(raw, itemPath, diag);
      });
  const OrderedJson *nativeInput = ownPtr(input, "policies");
  const OrderedJson *experimentalPoliciesInput =
      experimentalInput != nullptr && experimentalInput->is_object() ? ownPtr(*experimentalInput, "policies") : nullptr;
  if (!generated.empty() || !experimentalPolicies.empty() || !nativePolicies.empty() ||
      (nativeInput != nullptr && nativeInput->is_array()) ||
      (experimentalPoliciesInput != nullptr && experimentalPoliciesInput->is_array())) {
    OrderedJson out = OrderedJson::array();
    for (auto &item : generated) out.push_back(std::move(item));
    for (auto &item : experimentalPolicies) out.push_back(std::move(item));
    for (auto &item : nativePolicies) out.push_back(std::move(item));
    encoded["policies"] = std::move(out);
  }
}

void normalizeExperimental(const OrderedJson &input, OrderedJson &encoded, Diagnostics &diagnostics) {
  OrderedJson result = OrderedJson::object();
  const OrderedJson *experimental = ownPtr(input, "experimental");
  if (experimental != nullptr) {
    if (!experimental->is_object()) pushInvalid(Path{"experimental"}, diagnostics);
    if (experimental->is_object()) {
      static constexpr std::array<std::string_view, 5> unsupportedExperimental = {
          "disable_paste_summary", "batch_tool", "openTelemetry", "primary_tools", "continue_loop_on_deny"};
      for (const auto key : unsupportedExperimental) {
        unsupportedIfPresent(*experimental, std::string(key), Path{"experimental", std::string(key)}, diagnostics);
      }
      for (const std::string key : {"automations", "schedules"}) {
        if (!experimental->contains(key)) continue;
        diagnostics.push_back(cn::Diagnostic{
            DiagnosticKind::removed,
            Path{"experimental", key},
            "Use the top-level automations setting. Automations are enabled by default."});
      }
      static constexpr std::array<std::string_view, 41> fields = {
          "portable_shell_scanner",
          "codemode_vm",
          "session_tools",
          "all_flags",
          "todo",
          "media_blob",
          "session_asset",
          "artifacts",
          "console_watches",
          "model_promotions",
          "model_speeds",
          "full_codemode",
          "subagent_join",
          "codemode_repl",
          "codemode_shell_timeout",
          "codemode_agents",
          "machines",
          "home_memory",
          "project_overlay",
          "opencode_api",
          "compaction_jobs",
          "sqlite_fts",
          "portkey",
          "bifrost",
          "browser_stream_tunnel",
          "rich_media",
          "mcp_apps",
          "no_project",
          "sidebar_multi_select",
          "video_generate",
          "part_rows",
          "image_generate",
          "subagent_depth",
          "location_idle_timeout",
          "machine_relays",
      };
      for (const auto keyView : fields) {
        const std::string key(keyView);
        const OrderedJson *raw = ownPtr(*experimental, key);
        if (raw == nullptr) continue;
        OrderedJson temp = OrderedJson::object();
        temp[key] = *raw;
        const Path path{"experimental", key};
        auto decoded = decodeEncodedAt<config::experimental::Info>(temp, path, diagnostics);
        if (!decoded) continue;
        const auto found = decoded->find(key);
        if (found != decoded->end()) result[key] = *found;
      }
    }
  }
  if (!result.empty() || (experimental != nullptr && experimental->is_object() && experimental->empty())) {
    encoded["experimental"] = std::move(result);
  }
}

void normalizeWatcher(const OrderedJson &input, OrderedJson &encoded, Diagnostics &diagnostics) {
  const OrderedJson *watcher = ownPtr(input, "watcher");
  if (watcher == nullptr) return;
  if (!watcher->is_object()) {
    pushInvalid(Path{"watcher"}, diagnostics);
    return;
  }
  const OrderedJson *ignoreInput = ownPtr(*watcher, "ignore");
  auto ignore = decodeEncodedStringList(ignoreInput, Path{"watcher", "ignore"}, diagnostics);
  if (!ignore.empty() || (ignoreInput != nullptr && ignoreInput->is_array())) {
    OrderedJson out = OrderedJson::object();
    out["ignore"] = arrayOf(ignore);
    encoded["watcher"] = std::move(out);
  } else {
    encoded["watcher"] = OrderedJson::object();
  }
}

template <class Info, class Entry>
void normalizeSelection(const std::string &key, const OrderedJson &input, OrderedJson &encoded,
                        Diagnostics &diagnostics) {
  const OrderedJson *value = ownPtr(input, key);
  if (value == nullptr) return;
  if (value->is_boolean()) {
    auto decoded = decodeEncodedAt<Info>(*value, Path{key}, diagnostics);
    if (decoded) encoded[key] = *decoded;
    return;
  }
  auto entries = decodeMap(value, Path{key}, diagnostics,
                           [](const OrderedJson &raw, const Path &itemPath,
                              Diagnostics &diag) -> std::optional<OrderedJson> {
                             return decodeEncodedAt<Entry>(raw, itemPath, diag);
                           });
  if (value->is_object() && (value->empty() || !entries.empty())) encoded[key] = std::move(entries);
}

template <class T>
void applyNativeAtomic(const OrderedJson &input, const std::string &key, OrderedJson &encoded,
                       Diagnostics &diagnostics) {
  const OrderedJson *value = ownPtr(input, key);
  if (value == nullptr) return;
  auto decoded = decodeEncodedAt<T>(*value, Path{key}, diagnostics);
  if (!decoded) return;
  overlay(encoded, key, *decoded, Path{key}, diagnostics);
}

}  // namespace

namespace config_normalize {

Outcome normalize(const OrderedJson &input) {
  Outcome outcome;
  if (!input.is_object()) {
    outcome.normalized = false;
    outcome.diagnostics.push_back(Diagnostic{
        DiagnosticKind::invalid,
        Path{"$"},
        "rejected configuration because its root is not an object",
    });
    return outcome;
  }
  outcome.normalized = true;
  OrderedJson &encoded = outcome.encoded;
  Diagnostics &diagnostics = outcome.diagnostics;

  static constexpr std::array<std::string_view, 4> unsupportedTopLevel = {"logLevel", "server", "subagent_depth",
                                                                          "layout"};
  for (const auto key : unsupportedTopLevel) {
    unsupportedIfPresent(input, std::string(key), Path{std::string(key)}, diagnostics);
  }

  std::optional<OrderedJson> legacySnapshots;
  if (const OrderedJson *value = ownPtr(input, "snapshot")) {
    legacySnapshots = decodeEncodedAt<bool>(*value, Path{"snapshot"}, diagnostics);
  }
  std::optional<std::string> migratedUpdate;
  if (const OrderedJson *value = ownPtr(input, "autoupdate")) {
    if (value->is_boolean()) {
      migratedUpdate = value->get<bool>() ? "auto" : "disable";
    } else if (value->is_string() && value->get<std::string>() == "notify") {
      migratedUpdate = "notify";
    } else {
      pushInvalid(Path{"autoupdate"}, diagnostics);
    }
  }
  std::optional<OrderedJson> nativeUpdate;
  if (const OrderedJson *value = ownPtr(input, "update")) {
    nativeUpdate = decodeEncodedAt<config::UpdateMode>(*value, Path{"update"}, diagnostics);
  }
  std::optional<bool> legacyShare;
  if (const OrderedJson *value = ownPtr(input, "autoshare")) {
    legacyShare = decodeValueAt<bool>(*value, Path{"autoshare"}, diagnostics);
  }
  std::optional<OrderedJson> legacyMedia;
  if (const OrderedJson *value = ownPtr(input, "attachment")) {
    legacyMedia = decodeEncodedAt<config::media::Info>(*value, Path{"attachment"}, diagnostics);
  }
  if (legacyMedia) encoded["media"] = *legacyMedia;
  if (legacySnapshots) encoded["snapshots"] = *legacySnapshots;
  std::optional<OrderedJson> migratedUpdateValue;
  if (migratedUpdate) migratedUpdateValue = toOrdered(Json(*migratedUpdate));
  auto update = prefer(migratedUpdateValue, nativeUpdate, Path{"update"}, diagnostics);
  if (update) encoded["update"] = *update;
  if (legacyShare && *legacyShare) encoded["share"] = "auto";

  auto legacyReferences = decodeMap(
      ownPtr(input, "reference"), Path{"reference"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        return decodeEncodedAt<config::reference::Entry>(raw, path, diag);
      });
  auto nativeReferences = decodeMap(
      ownPtr(input, "references"), Path{"references"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        return decodeEncodedAt<config::reference::Entry>(raw, path, diag);
      });
  const OrderedJson *referenceInput = ownPtr(input, "reference");
  const OrderedJson *referencesInput = ownPtr(input, "references");
  mergeMap(encoded, "references", legacyReferences, nativeReferences,
           (referenceInput != nullptr && referenceInput->is_object()) ||
               (referencesInput != nullptr && referencesInput->is_object()),
           diagnostics);

  auto legacyCommands = decodeMap(
      ownPtr(input, "command"), Path{"command"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        auto info = decodeValueAt<config_command_v1::Info>(raw, path, diag);
        if (!info) return std::nullopt;
        return canonicalCommand(*info, path, diag);
      });
  diagnoseSelectionMap(ownPtr(input, "command"), Path{"command"}, diagnostics);
  auto nativeCommands = decodeMap(
      ownPtr(input, "commands"), Path{"commands"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        return decodeEncodedAt<config::command::Info>(raw, path, diag);
      });
  const OrderedJson *commandInput = ownPtr(input, "command");
  const OrderedJson *commandsInput = ownPtr(input, "commands");
  mergeMap(encoded, "commands", legacyCommands, nativeCommands,
           (commandInput != nullptr && commandInput->is_object()) ||
               (commandsInput != nullptr && commandsInput->is_object()),
           diagnostics);

  auto legacyAgents = decodeMap(
      ownPtr(input, "agent"), Path{"agent"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        auto info = decodeLegacyAgent(raw, path, diag);
        if (!info) return std::nullopt;
        return canonicalAgent(*info, path, diag);
      });
  std::optional<std::string> legacySmallModel;
  if (const OrderedJson *value = ownPtr(input, "small_model")) {
    legacySmallModel = decodeValueAt<std::string>(*value, Path{"small_model"}, diagnostics);
  }
  auto migratedSmallModel = cmg::modelSelection(legacySmallModel);
  if (legacySmallModel && !legacySmallModel->empty() && !migratedSmallModel) {
    pushUnsupported(Path{"small_model"}, "omitted unsupported legacy model reference", diagnostics);
  }
  if (migratedSmallModel) {
    OrderedJson title = OrderedJson::object();
    title["model"] = toOrdered(encodeValue<config::model::Selection>(*migratedSmallModel));
    const auto existing = legacyAgents.find("title");
    if (existing != legacyAgents.end() && existing->is_object()) {
      for (const auto &[key, value] : existing->items()) title[key] = value;
    }
    legacyAgents["title"] = std::move(title);
  }
  auto modeAgents = decodeMap(
      ownPtr(input, "mode"), Path{"mode"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        auto info = decodeLegacyAgent(raw, path, diag);
        if (!info) return std::nullopt;
        info->mode = lazycode::schema::agent::Mode::primary;
        return canonicalAgent(*info, path, diag);
      });
  auto migratedAgents = mergeMaps(legacyAgents, modeAgents, Path{"agents"}, diagnostics);

  const OrderedJson *agentsInput = ownPtr(input, "agents");
  OrderedJson transformedAgents;
  const OrderedJson *nativeAgentsInput = nullptr;
  if (agentsInput != nullptr) {
    if (agentsInput->is_object()) {
      transformedAgents = OrderedJson::object();
      for (const auto &[name, agent] : agentsInput->items()) {
        if (agent.is_object() && agent.contains("permissions")) {
          OrderedJson copy = agent;
          copy["permissions"] = renameTools(agent.at("permissions"));
          transformedAgents[name] = std::move(copy);
        } else {
          transformedAgents[name] = agent;
        }
      }
      nativeAgentsInput = &transformedAgents;
    } else {
      nativeAgentsInput = agentsInput;
    }
  }
  auto nativeAgents = decodeMap(
      nativeAgentsInput, Path{"agents"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        return decodeEncodedAt<config::agent::Info>(raw, path, diag);
      });
  diagnoseAgentUnsupported(ownPtr(input, "agent"), Path{"agent"}, diagnostics);
  diagnoseAgentUnsupported(ownPtr(input, "mode"), Path{"mode"}, diagnostics);
  const OrderedJson *modeInput = ownPtr(input, "mode");
  const bool agentsPresent =
      migratedSmallModel.has_value() || (ownPtr(input, "agent") != nullptr && ownPtr(input, "agent")->is_object()) ||
      (modeInput != nullptr && modeInput->is_object()) || (agentsInput != nullptr && agentsInput->is_object());
  mergeMap(encoded, "agents", migratedAgents, nativeAgents, agentsPresent, diagnostics);

  const OrderedJson *providerInput = ownPtr(input, "provider");
  auto legacyProviders = migrateProviders(providerInput, Path{"provider"}, diagnostics);
  auto nativeProviders = decodeMap(
      ownPtr(input, "providers"), Path{"providers"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        return decodeEncodedAt<config::provider::Info>(raw, path, diag);
      });
  const OrderedJson *providersInput = ownPtr(input, "providers");
  mergeMap(encoded, "providers", legacyProviders, nativeProviders,
           (providerInput != nullptr && providerInput->is_object()) ||
               (providersInput != nullptr && providersInput->is_object()),
           diagnostics);

  auto identities = decodeMap(
      ownPtr(input, "identities"), Path{"identities"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        return decodeEncodedAt<config::identity::Info>(raw, path, diag);
      });
  const OrderedJson *identitiesInput = ownPtr(input, "identities");
  if (!identities.empty() || (identitiesInput != nullptr && identitiesInput->is_object())) {
    encoded["identities"] = std::move(identities);
  }

  auto toolRules = migrateTools(ownPtr(input, "tools"), diagnostics);
  auto permissionRules = migratePermissions(ownPtr(input, "permission"), diagnostics);
  const OrderedJson *permissionsInput = ownPtr(input, "permissions");
  OrderedJson renamedPermissions;
  const OrderedJson *renamedPermissionsInput = permissionsInput;
  if (permissionsInput != nullptr && permissionsInput->is_array()) {
    renamedPermissions = renameTools(*permissionsInput);
    renamedPermissionsInput = &renamedPermissions;
  }
  auto nativePermissions = decodeList(
      renamedPermissionsInput, Path{"permissions"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        return decodeEncodedAt<permission::Rule>(raw, path, diag);
      });
  std::vector<OrderedJson> permissions;
  permissions.reserve(toolRules.size() + permissionRules.size() + nativePermissions.size());
  for (auto &rule : toolRules) permissions.push_back(std::move(rule));
  for (auto &rule : permissionRules) permissions.push_back(std::move(rule));
  for (auto &rule : nativePermissions) permissions.push_back(std::move(rule));
  if (!permissions.empty() || (permissionsInput != nullptr && permissionsInput->is_array())) {
    encoded["permissions"] = arrayOf(permissions);
  }

  auto legacyPlugins = decodeList(
      ownPtr(input, "plugin"), Path{"plugin"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        auto spec = decodeValueAt<config_plugin_v1::Spec>(raw, path, diag);
        if (!spec) return std::nullopt;
        if (const auto *name = std::get_if<std::string>(&*spec)) return toOrdered(Json(*name));
        const auto &entry = std::get<config_plugin_v1::Entry>(*spec);
        OrderedJson out = OrderedJson::object();
        out["package"] = entry.first;
        OrderedJson options = OrderedJson::object();
        for (const auto &[key, value] : entry.second) options[key] = toOrdered(value);
        out["options"] = std::move(options);
        return out;
      });
  auto nativePlugins = decodeList(
      ownPtr(input, "plugins"), Path{"plugins"}, diagnostics,
      [](const OrderedJson &raw, const Path &path, Diagnostics &diag) -> std::optional<OrderedJson> {
        return decodeEncodedAt<config::plugin::Plugin>(raw, path, diag);
      });
  const OrderedJson *pluginInput = ownPtr(input, "plugin");
  const OrderedJson *pluginsInput = ownPtr(input, "plugins");
  if (!legacyPlugins.empty() || !nativePlugins.empty() || (pluginInput != nullptr && pluginInput->is_array()) ||
      (pluginsInput != nullptr && pluginsInput->is_array())) {
    OrderedJson plugins = OrderedJson::array();
    for (auto &plugin : legacyPlugins) plugins.push_back(std::move(plugin));
    for (auto &plugin : nativePlugins) plugins.push_back(std::move(plugin));
    encoded["plugins"] = std::move(plugins);
  }

  normalizeSkills(input, encoded, diagnostics);
  normalizeMcp(input, encoded, diagnostics);
  normalizeCompaction(input, encoded, diagnostics);
  normalizePolicies(input, encoded, diagnostics);
  normalizeExperimental(input, encoded, diagnostics);
  normalizeWatcher(input, encoded, diagnostics);
  normalizeSelection<config::formatter::Info, config::formatter::Entry>("formatter", input, encoded, diagnostics);
  normalizeSelection<config::lsp::Info, config::lsp::Entry>("lsp", input, encoded, diagnostics);

  if (const OrderedJson *rawModel = ownPtr(input, "model")) {
    auto model = decodeValueAt<config::model::Selection>(*rawModel, Path{"model"}, diagnostics);
    if (model) {
      OrderedJson selected = OrderedJson::object();
      selected["providerID"] = cmg::providerID(model->providerID);
      selected["model"] = model->model;
      if (model->variant) selected["variant"] = *model->variant;
      encoded["model"] = std::move(selected);
    }
  }

  applyNativeAtomic<std::string>(input, "$schema", encoded, diagnostics);
  applyNativeAtomic<std::string>(input, "shell", encoded, diagnostics);
  applyNativeAtomic<std::string>(input, "default_agent", encoded, diagnostics);
  applyNativeAtomic<config::ShareMode>(input, "share", encoded, diagnostics);
  applyNativeAtomic<config::Enterprise>(input, "enterprise", encoded, diagnostics);
  applyNativeAtomic<std::string>(input, "username", encoded, diagnostics);
  applyNativeAtomic<std::string>(input, "timezone", encoded, diagnostics);
  applyNativeAtomic<bool>(input, "automations", encoded, diagnostics);
  applyNativeAtomic<bool>(input, "snapshots", encoded, diagnostics);
  applyNativeAtomic<config::media::Info>(input, "media", encoded, diagnostics);
  applyNativeAtomic<config::tool_output::Info>(input, "tool_output", encoded, diagnostics);
  applyNativeAtomic<config::websearch::Selection>(input, "websearch", encoded, diagnostics);
  applyNativeAtomic<config::worktree::Info>(input, "worktree", encoded, diagnostics);
  applyNativeAtomic<config::warming::Warming>(input, "warming", encoded, diagnostics);

  auto instructions = decodeEncodedStringList(ownPtr(input, "instructions"), Path{"instructions"}, diagnostics);
  const OrderedJson *instructionsInput = ownPtr(input, "instructions");
  if (!instructions.empty() || (instructionsInput != nullptr && instructionsInput->is_array())) {
    encoded["instructions"] = arrayOf(instructions);
  }

  return outcome;
}

Outcome normalize(const Json &input) {
  OrderedJson ordered = input;
  return normalize(ordered);
}

}  // namespace config_normalize

}  // namespace lazycode::schema
