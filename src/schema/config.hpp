#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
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
#include "schema/event.hpp"
#include "schema/permission.hpp"

namespace lazycode::schema::config {

// The stable public identifier of the config entry union.
inline constexpr std::string_view entryIdentifier = "Config.Entry";

enum class UpdateMode { disable, notify, auto_ };
std::string_view toString(UpdateMode value);

enum class ShareMode { manual, auto_, disabled };
std::string_view toString(ShareMode value);

struct Enterprise {
  std::optional<std::string> url;

  bool operator==(const Enterprise &) const = default;
};

struct Info {
  std::optional<std::string> schema_;
  std::optional<std::string> shell;
  std::optional<config::model::Selection> model;
  std::optional<std::string> default_agent;
  std::optional<UpdateMode> update;
  std::optional<ShareMode> share;
  std::optional<Enterprise> enterprise;
  std::optional<std::string> username;
  std::optional<std::string> timezone;
  std::optional<bool> automations;
  std::optional<permission::Ruleset> permissions;
  std::optional<std::vector<config::policy::Info>> policies;
  std::optional<std::map<std::string, config::agent::Info>> agents;
  std::optional<bool> snapshots;
  std::optional<config::watcher::Info> watcher;
  std::optional<config::formatter::Info> formatter;
  std::optional<config::lsp::Info> lsp;
  std::optional<config::media::Info> media;
  std::optional<config::tool_output::Info> tool_output;
  std::optional<config::mcp::Info> mcp;
  std::optional<config::compaction::Info> compaction;
  std::optional<std::vector<std::string>> skills;
  std::optional<std::map<std::string, config::command::Info>> commands;
  std::optional<std::vector<std::string>> instructions;
  std::optional<config::reference::Info> references;
  std::optional<config::websearch::Selection> websearch;
  std::optional<config::plugin::Plugins> plugins;
  std::optional<config::worktree::Info> worktree;
  std::optional<config::warming::Warming> warming;
  std::optional<std::map<std::string, config::provider::Info>> providers;
  std::optional<std::map<std::string, config::identity::Info>> identities;
  std::optional<config::experimental::Info> experimental;

  bool operator==(const Info &) const = default;
};

// A null model clears the agent's model; a string sets it.
struct AgentPatch {
  std::optional<std::optional<std::string>> model;

  bool operator==(const AgentPatch &) const = default;
};

struct Patch {
  std::optional<std::optional<std::string>> shell;
  std::optional<std::map<std::string, AgentPatch>> agents;
  struct Experimental {
    std::optional<std::optional<bool>> mcp_apps;

    bool operator==(const Experimental &) const = default;
  };
  std::optional<Experimental> experimental;

  bool operator==(const Patch &) const = default;
};

struct Document {
  std::optional<std::string> path;
  Info info;

  bool operator==(const Document &) const = default;
};

struct Directory {
  std::string path;

  bool operator==(const Directory &) const = default;
};

using Entry = std::variant<Document, Directory>;

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::config

namespace lazycode::schema {

template <>
struct Codec<config::Enterprise> {
  static config::Enterprise decode(const Json &value);
  static Json encode(const config::Enterprise &value);
};

template <>
struct Codec<config::UpdateMode> {
  static config::UpdateMode decode(const Json &value);
  static Json encode(config::UpdateMode value);
};

template <>
struct Codec<config::ShareMode> {
  static config::ShareMode decode(const Json &value);
  static Json encode(config::ShareMode value);
};

template <>
struct Codec<config::AgentPatch> {
  static config::AgentPatch decode(const Json &value);
  static Json encode(const config::AgentPatch &value);
};

template <>
struct Codec<config::Patch> {
  static config::Patch decode(const Json &value);
  static Json encode(const config::Patch &value);
};

template <>
struct Codec<config::Info> {
  static config::Info decode(const Json &value);
  static Json encode(const config::Info &value);
};

template <>
struct Codec<config::Document> {
  static config::Document decode(const Json &value);
  static Json encode(const config::Document &value);
};

template <>
struct Codec<config::Directory> {
  static config::Directory decode(const Json &value);
  static Json encode(const config::Directory &value);
};

template <>
struct Codec<config::Entry> {
  static config::Entry decode(const Json &value);
  static Json encode(const config::Entry &value);
};

}  // namespace lazycode::schema
