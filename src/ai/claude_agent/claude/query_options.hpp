#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::claude::query_options {

// Environment values applied after the caller's environment and connection
// details. nullopt unsets the variable.
const std::map<std::string, std::optional<std::string>> &isolationEnv();

struct Connection {
  std::optional<schema::Json> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<schema::Json> body;
};

using EnvLookup = std::function<std::optional<std::string>(const std::string &)>;

// Expands a single configDir or a list of them into absolute paths. Claude
// Code does not expand ~, so do it here before Claude Code or our own
// transcript lookup sees the folder.
std::vector<std::string> configDirs(const std::optional<schema::Json> &value,
                                    std::optional<std::string> home = std::nullopt);

std::map<std::string, std::string> connectionEnv(const Connection &connection,
                                                 std::optional<std::string> home = std::nullopt);

// Claude Code keeps its state in ~/.claude.json only while CLAUDE_CONFIG_DIR is
// unset. Naming the default folder moves that to ~/.claude/.claude.json, which
// can hold an older model list, so drop it unless the process environment
// already sets the folder.
std::map<std::string, std::string> withoutDefaultFolder(
    const std::map<std::string, std::string> &connection, const EnvLookup &env,
    std::optional<std::string> home = std::nullopt);

}  // namespace lazycode::ai::claude_agent::claude::query_options
