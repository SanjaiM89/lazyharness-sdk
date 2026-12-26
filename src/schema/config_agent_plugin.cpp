#include "schema/config_agent_plugin.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

#include "schema/permission_policy.hpp"
#include "schema/v1/config_agent.hpp"
#include "schema/v1/config_migrate.hpp"
#include "util/config_markdown.hpp"
#include "util/fs_util.hpp"
#include "util/media.hpp"

namespace lazycode::schema::config_agent_plugin {

namespace {

bool isJsTrimSpace(unsigned char value) {
  return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' || value == '\v';
}

std::string trim(std::string_view value) {
  size_t start = 0;
  size_t end = value.size();
  while (start < end && isJsTrimSpace(static_cast<unsigned char>(value[start]))) ++start;
  while (end > start && isJsTrimSpace(static_cast<unsigned char>(value[end - 1]))) --end;
  return std::string(value.substr(start, end - start));
}

const std::set<std::string_view> &agentKeys() {
  static const std::set<std::string_view> keys = {
      "name", "variant", "model", "request", "system", "description", "mode",
      "hidden", "color", "steps", "disabled", "permissions",
  };
  return keys;
}

bool hasNativeKey(const Json &data) {
  for (const auto key : nativeKeys) {
    if (data.contains(std::string(key))) return true;
  }
  return false;
}

bool hasKey(const Json &data, std::string_view key) {
  return data.is_object() && data.find(std::string(key)) != data.end();
}

std::string deriveName(const SourceFile &file, const Json &data) {
  if (const auto found = data.find("name"); found != data.end() && found->is_string()) return found->get<std::string>();
  const util::media::PathFlavor flavor = util::media::pathFlavor(file.directory);
  std::string relative = flavor.relative(file.directory, file.filepath);
  std::replace(relative.begin(), relative.end(), '\\', '/');
  for (const auto prefix : sourceDirectories) {
    const std::string leading = std::string(prefix) + "/";
    if (relative.starts_with(leading)) {
      relative.erase(0, leading.size());
      break;
    }
  }
  if (relative.ends_with(".md")) relative.erase(relative.size() - 3);
  return relative;
}

std::vector<std::string> scanFiles(const std::string &directory, const std::string &pattern) {
  util::glob::Options options;
  options.cwd = directory;
  options.absolute = true;
  options.dot = true;
  options.symlink = true;
  options.ignore = util::fs_util::ignoreGlobs();
  return util::fs_util::scan(pattern, options);
}

}  // namespace

bool isPathAction(std::string_view action) {
  for (const auto item : permission_policy::pathActions) {
    if (item == action) return true;
  }
  return false;
}

std::string expandHome(const std::string &resource, const std::string &home) {
  if (resource == "~" || resource == "$HOME") return home;
  std::optional<std::string> relative;
  if (resource.starts_with("~/")) {
    relative = resource.substr(2);
  } else if (resource.starts_with("$HOME/") || resource.starts_with("$HOME\\")) {
    relative = resource.substr(6);
  }
  if (!relative) return resource;
  const util::media::PathFlavor flavor(!home.starts_with("/"));
  return flavor.join({home, *relative});
}

permission::Ruleset expandPermissions(const permission::Ruleset &rules, const std::string &home) {
  permission::Ruleset out;
  out.reserve(rules.size());
  for (const auto &rule : rules) {
    if (isPathAction(rule.action)) {
      out.push_back(permission::Rule{rule.action, expandHome(rule.resource, home), rule.effect});
    } else {
      out.push_back(rule);
    }
  }
  return out;
}

std::vector<SourceFile> discover(const std::string &directory, const Scan &scan) {
  std::vector<SourceFile> out;
  try {
    for (const auto &source : legacySources) {
      const std::string pattern(source.pattern);
      std::vector<std::string> files =
          scan ? scan(directory, pattern) : scanFiles(directory, pattern);
      std::sort(files.begin(), files.end());
      for (auto &filepath : files) {
        out.push_back(SourceFile{directory, std::move(filepath), source.primary});
      }
    }
  } catch (...) {
    return {};
  }
  return out;
}

std::optional<config::Document> decode(const SourceFile &file, std::string_view content) {
  if (content.empty()) return std::nullopt;
  const auto markdown = util::config_markdown::parseOption(content);
  if (!markdown || !markdown->data.is_object()) return std::nullopt;
  const Json &data = markdown->data;
  const std::string name = deriveName(file, data);
  const std::string body = trim(markdown->content);

  bool unsupported = false;
  for (const auto &[key, _] : data.items()) {
    if (!agentKeys().contains(key)) {
      unsupported = true;
      break;
    }
  }
  const bool legacy = unsupported && !hasNativeKey(data);

  config::agent::Info agent;
  try {
    if (legacy) {
      Json input = data;
      if (!hasKey(input, "name")) input["name"] = name;
      input["prompt"] = body;
      const config_agent_v1::Info decoded = config_agent_v1::decode(input);
      agent = config_migrate_v1::migrateAgent(decoded);
    } else {
      Json input = util::config_markdown::joinLegacyVariant(data);
      input["system"] = body;
      agent = Codec<config::agent::Info>::decode(input);
    }
  } catch (const DecodeFailure &) {
    return std::nullopt;
  }

  // Native rules may still name the media tools by their old experimental
  // names.
  if (agent.permissions) {
    for (auto &rule : *agent.permissions) {
      rule.action = config_migrate_v1::renamedTool(rule.action);
    }
  }
  if (file.primary) agent.mode = agent::Mode::primary;

  config::Document document;
  document.path = file.filepath;
  document.info.agents = std::map<std::string, config::agent::Info>{{name, std::move(agent)}};
  return document;
}

}  // namespace lazycode::schema::config_agent_plugin
