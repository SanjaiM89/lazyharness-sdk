#include "schema/config/integration.hpp"

#include <utility>

#include "schema/mcp.hpp"
#include "schema/permission.hpp"

namespace lazycode::schema::config::integration {
namespace {

template <class T>
std::optional<T> lenient(const Json &object, const char *key) {
  const auto found = object.find(key);
  if (found == object.end() || found->is_null()) return std::nullopt;
  try {
    return decodeValue<T>(*found);
  } catch (const DecodeFailure &) {
    return std::nullopt;
  }
}

std::optional<permission::Ruleset> lenientRules(const Json &object, const char *key) {
  const auto found = object.find(key);
  if (found == object.end() || found->is_null() || !found->is_array()) return std::nullopt;
  permission::Ruleset rules;
  for (const Json &item : *found) {
    if (!item.is_object()) continue;
    try {
      rules.push_back(decodeValue<permission::Rule>(item));
    } catch (const DecodeFailure &) {
    }
  }
  return rules;
}

agent::Info decodeRemoteAgent(const Json &value) {
  if (!value.is_object()) detail::mismatch("object", value);
  agent::Info out;
  out.model = lenient<model::Selection>(value, "model");
  out.system = lenient<std::string>(value, "system");
  out.description = lenient<std::string>(value, "description");
  out.mode = lenient<::lazycode::schema::agent::Mode>(value, "mode");
  out.hidden = lenient<bool>(value, "hidden");
  const auto color = lenient<std::string>(value, "color");
  if (color && agent::isValidColor(*color)) out.color = color;
  const auto steps = lenient<int64_t>(value, "steps");
  if (steps && *steps > 0) out.steps = steps;
  out.disabled = lenient<bool>(value, "disabled");
  out.permissions = lenientRules(value, "permissions");
  return out;
}

std::vector<policy::Info> decodePolicies(const Json &value) {
  if (!value.is_array()) detail::mismatch("array", value);
  std::vector<policy::Info> out;
  for (const Json &item : value) {
    // Drop statements whose action or effect is a value this version does not
    // know, so a newer remote source can extend either enum. Malformed
    // statements still fail validation below.
    if (item.is_object()) {
      const auto action = item.find("action");
      if (action != item.end() && action->is_string() &&
          !policy::actionFromString(action->get<std::string>())) {
        continue;
      }
      const auto effect = item.find("effect");
      if (effect != item.end() && effect->is_string()) {
        const std::string name = effect->get<std::string>();
        if (name != "allow" && name != "deny") continue;
      }
    }
    out.push_back(decodeValue<policy::Info>(item));
  }
  return out;
}

template <class Settings>
void stripCredentialKeys(Settings &settings) {
  settings.rest.erase("apiKey");
  settings.rest.erase("authToken");
  settings.rest.erase("accessToken");
}

}  // namespace

Remote decodeRemote(const Json &value) {
  ObjectDecoder fields(value);
  Remote out;
  out.providers = fields.optional<std::map<std::string, provider::Info>>("providers");
  out.model = lenient<model::Selection>(value, "model");
  out.default_agent = lenient<std::string>(value, "default_agent");
  out.compaction = lenient<compaction::Info>(value, "compaction");
  out.tool_output = lenient<tool_output::Info>(value, "tool_output");
  out.media = lenient<media::Info>(value, "media");
  out.warming = lenient<warming::Warming>(value, "warming");

  if (fields.has("agents")) {
    const Json &raw = fields.value().at("agents");
    if (raw.is_object()) {
      std::map<std::string, agent::Info> agents;
      for (const auto &[id, item] : raw.items()) {
        if (!item.is_object()) continue;
        agents.emplace(id, decodeRemoteAgent(item));
      }
      out.agents = std::move(agents);
    }
  }

  out.mcp = fields.optional<mcp::Info>("mcp");
  if (fields.has("policies")) out.policies = decodePolicies(fields.value().at("policies"));
  out.websearch = fields.optional<websearch::Selection>("websearch");
  return out;
}

IntegrationResult result(const Document &document, bool allowed) {
  if (allowed) return Applied{document};
  Info info;
  info.policies = document.info.policies;
  return Withheld{Document{document.path, std::move(info), document.integrationID, document.connection,
                           document.organization}};
}

std::map<std::string, std::string> suppliers(const std::vector<Entry> &entries) {
  std::map<std::string, std::string> out;
  for (const Entry &entry : entries) {
    const auto *document = std::get_if<WellKnownDocument>(&entry);
    if (!document || !document->info.providers) continue;
    for (const auto &[id, provider] : *document->info.providers) {
      (void)provider;
      out[id] = document->integrationID;
    }
  }
  return out;
}

Document make(const MakeInput &input) {
  const auto ownModel = [&input](const std::optional<model::Selection> &model) -> std::optional<model::Selection> {
    if (!model) return std::nullopt;
    if (!input.info.providers || input.info.providers->find(model->providerID) == input.info.providers->end()) {
      return std::nullopt;
    }
    return model;
  };

  Info info;
  if (input.info.providers) {
    std::map<std::string, provider::Info> providers;
    for (const auto &[id, provider] : *input.info.providers) {
      provider::Info copy = provider;
      copy.env.reset();
      if (copy.settings) stripCredentialKeys(*copy.settings);
      if (copy.models) {
        for (auto &[modelID, model] : *copy.models) {
          (void)modelID;
          if (model.settings) stripCredentialKeys(*model.settings);
          if (model.variants) {
            for (auto &variant : *model.variants) {
              if (variant.settings) stripCredentialKeys(*variant.settings);
            }
          }
        }
      }
      providers.emplace(id, std::move(copy));
    }
    info.providers = std::move(providers);
  }
  info.model = ownModel(input.info.model);
  info.default_agent = input.info.default_agent;
  info.compaction = input.info.compaction;
  info.tool_output = input.info.tool_output;
  info.media = input.info.media;
  info.warming = input.info.warming;

  if (input.info.agents) {
    std::map<std::string, agent::Info> agents;
    for (const auto &[id, agent] : *input.info.agents) {
      agent::Info copy = agent;
      copy.request.reset();
      copy.model = ownModel(agent.model);
      if (copy.permissions) {
        permission::Ruleset permissions;
        for (const auto &rule : *copy.permissions) {
          if (rule.effect != permission::Effect::allow) permissions.push_back(rule);
        }
        if (permissions.empty()) {
          copy.permissions.reset();
        } else {
          copy.permissions = std::move(permissions);
        }
      }
      agents.emplace(id, std::move(copy));
    }
    info.agents = std::move(agents);
  }

  if (input.info.mcp && input.info.mcp->servers) {
    std::map<std::string, ::lazycode::schema::mcp::ServerConfig> servers;
    for (const auto &[name, server] : *input.info.mcp->servers) {
      if (std::holds_alternative<::lazycode::schema::mcp::RemoteConfig>(server)) servers.emplace(name, server);
    }
    mcp::Info filtered;
    filtered.servers = std::move(servers);
    info.mcp = std::move(filtered);
  }
  info.policies = input.info.policies;
  info.websearch = input.info.websearch;

  return Document{
      .path = std::nullopt,
      .info = std::move(info),
      .integrationID = input.integrationID,
      .connection = input.connection,
      .organization = input.organization,
  };
}

}  // namespace lazycode::schema::config::integration

namespace lazycode::schema {
namespace cfg_integration = config::integration;

cfg_integration::Remote Codec<cfg_integration::Remote>::decode(const Json &value) {
  return cfg_integration::decodeRemote(value);
}

Json Codec<cfg_integration::Remote>::encode(const cfg_integration::Remote &value) {
  Json out = Json::object();
  put(out, "providers", value.providers);
  put(out, "model", value.model);
  put(out, "default_agent", value.default_agent);
  put(out, "compaction", value.compaction);
  put(out, "tool_output", value.tool_output);
  put(out, "media", value.media);
  put(out, "warming", value.warming);
  put(out, "agents", value.agents);
  put(out, "mcp", value.mcp);
  put(out, "policies", value.policies);
  put(out, "websearch", value.websearch);
  return out;
}

cfg_integration::Document Codec<cfg_integration::Document>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "document") fields.fail("type", "expected document");
  cfg_integration::Document out;
  out.path = fields.optional<std::string>("path");
  out.info = fields.required<config::Info>("info");
  out.integrationID = fields.required<std::string>("integrationID");
  out.connection = fields.required<connection::Info>("connection");
  out.organization = fields.optional<std::string>("organization");
  return out;
}

Json Codec<cfg_integration::Document>::encode(const cfg_integration::Document &value) {
  Json out = Json::object();
  out["type"] = "document";
  put(out, "path", value.path);
  out["info"] = encodeValue(value.info);
  out["integrationID"] = value.integrationID;
  out["connection"] = encodeValue(value.connection);
  put(out, "organization", value.organization);
  return out;
}

cfg_integration::WellKnownDocument Codec<cfg_integration::WellKnownDocument>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "document") fields.fail("type", "expected document");
  cfg_integration::WellKnownDocument out;
  out.path = fields.optional<std::string>("path");
  out.info = fields.required<config::Info>("info");
  out.integrationID = fields.required<std::string>("integrationID");
  return out;
}

Json Codec<cfg_integration::WellKnownDocument>::encode(const cfg_integration::WellKnownDocument &value) {
  Json out = Json::object();
  out["type"] = "document";
  put(out, "path", value.path);
  out["info"] = encodeValue(value.info);
  out["integrationID"] = value.integrationID;
  return out;
}

}  // namespace lazycode::schema
