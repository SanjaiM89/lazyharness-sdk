#include "protocol/client.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>

#include "protocol/api_registry.hpp"

namespace lazycode::protocol::client {

Api clientApi() { return makeDefaultApi(); }

const std::map<std::string, std::string> &groupNames() {
  static const std::map<std::string, std::string> names = {
      {"server.server", "server"},       {"server.debug", "debug"},
      {"server.migration", "migration"}, {"server.location", "location"},
      {"server.agent", "agent"},         {"server.plugin", "plugin"},
      {"server.session", "session"},     {"server.message", "message"},
      {"server.model", "model"},         {"server.generate", "generate"},
      {"server.voice", "voice"},         {"server.provider", "provider"},
      {"server.integration", "integration"},
      {"server.websearch", "websearch"}, {"server.usage", "usage"},
      {"server.flag", "flag"},           {"server.credential", "credential"},
      {"server.form", "form"},           {"server.permission", "permission"},
      {"server.fs", "file"},             {"server.command", "command"},
      {"server.skill", "skill"},         {"server.rpc", "rpc"},
      {"server.event", "event"},         {"server.pty", "pty"},
      {"server.experimental", "experimental"},
      {"server.shell", "shell"},         {"server.mcp", "mcp"},
      {"server.reference", "reference"}, {"server.project", "project"},
      {"server.worktree", "worktree"},   {"server.vcs", "vcs"},
      {"server.config", "config"},
  };
  return names;
}

std::optional<std::string> clientNamespace(const Route &endpoint) {
  if (endpoint.path == "/api/experimental" || endpoint.path.starts_with("/api/experimental/")) return "experimental";
  return std::nullopt;
}

const std::set<std::string> &deprecatedClientPaths() {
  static const std::set<std::string> paths = {
      "config.update",         "file.unwatch",       "file.watch",
      "file.write",            "generate.decisions", "generate.image",
      "generate.text",         "integration.wellknown.add",
      "mcp.add",               "mcp.client.token",   "mcp.connect",
      "mcp.disconnect",        "mcp.remove",         "migration.v1.status",
      "session.export",        "session.import",     "session.instructions.entry.list",
      "session.instructions.entry.put",                "session.instructions.entry.remove",
      "session.log",           "session.skill",      "session.stats",
      "session.wait",          "usage.limits",       "voice.models",
      "voice.session",
  };
  return paths;
}

const std::set<std::string> &promiseOmitEndpoints() {
  static const std::set<std::string> endpoints = {
      "pty.connect", "persistentPty.connect", "mcp.client", "machine.link", "generate.textLegacy",
  };
  return endpoints;
}

const std::set<std::string> &effectOmitEndpoints() {
  static const std::set<std::string> endpoints = {
      "fs.read",   "fs.write",   "media.get", "artifacts.view", "skill.file",
      "pty.connect", "persistentPty.connect", "mcp.client", "machine.link", "generate.textLegacy",
  };
  return endpoints;
}

}  // namespace lazycode::protocol::client
