#include "schema/config.hpp"

namespace lazycode::schema::config {

std::string_view toString(UpdateMode value) {
  switch (value) {
    case UpdateMode::disable: return "disable";
    case UpdateMode::notify: return "notify";
    case UpdateMode::auto_: return "auto";
  }
  return "disable";
}

std::string_view toString(ShareMode value) {
  switch (value) {
    case ShareMode::manual: return "manual";
    case ShareMode::auto_: return "auto";
    case ShareMode::disabled: return "disabled";
  }
  return "manual";
}

namespace events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "config.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::config

namespace lazycode::schema {
namespace cfg = config;

cfg::Enterprise Codec<cfg::Enterprise>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg::Enterprise out;
  out.url = fields.optional<std::string>("url");
  return out;
}

Json Codec<cfg::Enterprise>::encode(const cfg::Enterprise &value) {
  Json out = Json::object();
  put(out, "url", value.url);
  return out;
}

cfg::UpdateMode Codec<cfg::UpdateMode>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "disable") return cfg::UpdateMode::disable;
  if (text == "notify") return cfg::UpdateMode::notify;
  if (text == "auto") return cfg::UpdateMode::auto_;
  detail::mismatch("an update mode", value);
}

Json Codec<cfg::UpdateMode>::encode(cfg::UpdateMode value) { return std::string(cfg::toString(value)); }

cfg::ShareMode Codec<cfg::ShareMode>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "manual") return cfg::ShareMode::manual;
  if (text == "auto") return cfg::ShareMode::auto_;
  if (text == "disabled") return cfg::ShareMode::disabled;
  detail::mismatch("a share mode", value);
}

Json Codec<cfg::ShareMode>::encode(cfg::ShareMode value) { return std::string(cfg::toString(value)); }

cfg::AgentPatch Codec<cfg::AgentPatch>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg::AgentPatch out;
  if (fields.has("model")) {
    const Json model = fields.value().at("model");
    if (model.is_null()) {
      out.model = std::optional<std::string>();
    } else {
      const std::string text = Codec<std::string>::decode(model);
      if (!config::model::isValidShort(text)) fields.fail("model", "expected a model reference");
      out.model = text;
    }
  }
  return out;
}

Json Codec<cfg::AgentPatch>::encode(const cfg::AgentPatch &value) {
  Json out = Json::object();
  if (value.model) {
    out["model"] = *value.model ? Json(**value.model) : Json(nullptr);
  }
  return out;
}

cfg::Patch Codec<cfg::Patch>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg::Patch out;
  if (fields.has("shell")) {
    const Json shell = fields.value().at("shell");
    if (shell.is_null()) {
      out.shell = std::optional<std::string>();
    } else {
      out.shell = Codec<std::string>::decode(shell);
    }
  }
  out.agents = fields.optional<std::map<std::string, cfg::AgentPatch>>("agents");
  if (fields.has("experimental")) {
    ObjectDecoder experimentalFields(fields.value().at("experimental"));
    cfg::Patch::Experimental experimental;
    if (experimentalFields.has("mcp_apps")) {
      const Json item = experimentalFields.value().at("mcp_apps");
      experimental.mcp_apps =
          item.is_null() ? std::optional<bool>() : std::optional<bool>(Codec<bool>::decode(item));
    }
    out.experimental = std::move(experimental);
  }
  return out;
}

Json Codec<cfg::Patch>::encode(const cfg::Patch &value) {
  Json out = Json::object();
  if (value.shell) out["shell"] = *value.shell ? Json(**value.shell) : Json(nullptr);
  put(out, "agents", value.agents);
  if (value.experimental) {
    Json experimental = Json::object();
    if (value.experimental->mcp_apps) {
      experimental["mcp_apps"] =
          *value.experimental->mcp_apps ? Json(**value.experimental->mcp_apps) : Json(nullptr);
    }
    out["experimental"] = std::move(experimental);
  }
  return out;
}

cfg::Info Codec<cfg::Info>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg::Info out;
  out.schema_ = fields.optional<std::string>("$schema");
  out.shell = fields.optional<std::string>("shell");
  out.model = fields.optional<config::model::Selection>("model");
  out.default_agent = fields.optional<std::string>("default_agent");
  out.update = fields.optional<cfg::UpdateMode>("update");
  out.share = fields.optional<cfg::ShareMode>("share");
  if (fields.has("enterprise")) {
    ObjectDecoder enterpriseFields(fields.value().at("enterprise"));
    cfg::Enterprise enterprise;
    enterprise.url = enterpriseFields.optional<std::string>("url");
    out.enterprise = std::move(enterprise);
  }
  out.username = fields.optional<std::string>("username");
  out.timezone = fields.optional<std::string>("timezone");
  out.automations = fields.optional<bool>("automations");
  out.permissions = fields.optional<permission::Ruleset>("permissions");
  out.policies = fields.optional<std::vector<config::policy::Info>>("policies");
  out.agents = fields.optional<std::map<std::string, config::agent::Info>>("agents");
  out.snapshots = fields.optional<bool>("snapshots");
  out.watcher = fields.optional<config::watcher::Info>("watcher");
  out.formatter = fields.optional<config::formatter::Info>("formatter");
  out.lsp = fields.optional<config::lsp::Info>("lsp");
  out.media = fields.optional<config::media::Info>("media");
  out.tool_output = fields.optional<config::tool_output::Info>("tool_output");
  out.mcp = fields.optional<config::mcp::Info>("mcp");
  out.compaction = fields.optional<config::compaction::Info>("compaction");
  out.skills = fields.optional<std::vector<std::string>>("skills");
  out.commands = fields.optional<std::map<std::string, config::command::Info>>("commands");
  out.instructions = fields.optional<std::vector<std::string>>("instructions");
  out.references = fields.optional<config::reference::Info>("references");
  out.websearch = fields.optional<config::websearch::Selection>("websearch");
  out.plugins = fields.optional<config::plugin::Plugins>("plugins");
  out.worktree = fields.optional<config::worktree::Info>("worktree");
  out.warming = fields.optional<config::warming::Warming>("warming");
  out.providers = fields.optional<std::map<std::string, config::provider::Info>>("providers");
  out.identities = fields.optional<std::map<std::string, config::identity::Info>>("identities");
  out.experimental = fields.optional<config::experimental::Info>("experimental");
  return out;
}

Json Codec<cfg::Info>::encode(const cfg::Info &value) {
  Json out = Json::object();
  put(out, "$schema", value.schema_);
  put(out, "shell", value.shell);
  put(out, "model", value.model);
  put(out, "default_agent", value.default_agent);
  put(out, "update", value.update);
  put(out, "share", value.share);
  put(out, "enterprise", value.enterprise);
  put(out, "username", value.username);
  put(out, "timezone", value.timezone);
  put(out, "automations", value.automations);
  put(out, "permissions", value.permissions);
  put(out, "policies", value.policies);
  put(out, "agents", value.agents);
  put(out, "snapshots", value.snapshots);
  put(out, "watcher", value.watcher);
  put(out, "formatter", value.formatter);
  put(out, "lsp", value.lsp);
  put(out, "media", value.media);
  put(out, "tool_output", value.tool_output);
  put(out, "mcp", value.mcp);
  put(out, "compaction", value.compaction);
  put(out, "skills", value.skills);
  put(out, "commands", value.commands);
  put(out, "instructions", value.instructions);
  put(out, "references", value.references);
  put(out, "websearch", value.websearch);
  put(out, "plugins", value.plugins);
  put(out, "worktree", value.worktree);
  put(out, "warming", value.warming);
  put(out, "providers", value.providers);
  put(out, "identities", value.identities);
  put(out, "experimental", value.experimental);
  return out;
}

cfg::Document Codec<cfg::Document>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "document") fields.fail("type", "expected document");
  cfg::Document out;
  out.path = fields.optional<std::string>("path");
  out.info = fields.required<cfg::Info>("info");
  return out;
}

Json Codec<cfg::Document>::encode(const cfg::Document &value) {
  Json out = Json::object();
  out["type"] = "document";
  put(out, "path", value.path);
  out["info"] = encodeValue(value.info);
  return out;
}

cfg::Directory Codec<cfg::Directory>::decode(const Json &value) {
  ObjectDecoder fields(value);
  if (fields.required<std::string>("type") != "directory") fields.fail("type", "expected directory");
  cfg::Directory out;
  out.path = fields.required<std::string>("path");
  return out;
}

Json Codec<cfg::Directory>::encode(const cfg::Directory &value) {
  return Json{{"type", "directory"}, {"path", value.path}};
}

cfg::Entry Codec<cfg::Entry>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("type");
  if (type == "document") return decodeValue<cfg::Document>(value);
  if (type == "directory") return decodeValue<cfg::Directory>(value);
  fields.fail("type", "unknown config entry");
}

Json Codec<cfg::Entry>::encode(const cfg::Entry &value) {
  return std::visit([](const auto &item) { return encodeValue(item); }, value);
}

}  // namespace lazycode::schema
