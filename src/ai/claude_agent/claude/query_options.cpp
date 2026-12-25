#include "ai/claude_agent/claude/query_options.hpp"

#include <cstdlib>
#include <filesystem>
#include <utility>

namespace lazycode::ai::claude_agent::claude::query_options {

namespace {

using Json = lazycode::schema::Json;

std::string homeDirectory(const std::optional<std::string> &overrideHome) {
  if (overrideHome) return *overrideHome;
  const char *home = std::getenv("HOME");
  return home == nullptr ? std::string() : std::string(home);
}

std::string normalizePath(const std::filesystem::path &value) {
  std::string result = value.lexically_normal().string();
  while (result.size() > 1 && result.back() == '/') result.pop_back();
  return result;
}

std::string absolutePath(const std::string &value) {
  std::filesystem::path path(value);
  if (path.is_relative()) path = std::filesystem::current_path() / path;
  return normalizePath(path);
}

std::string defaultClaudeFolder(const std::optional<std::string> &home) {
  return (std::filesystem::path(homeDirectory(home)) / ".claude").lexically_normal().string();
}

const Json *setting(const Connection &connection, const char *name) {
  if (!connection.settings || !connection.settings->is_object()) return nullptr;
  const auto found = connection.settings->find(name);
  return found == connection.settings->end() ? nullptr : &*found;
}

std::optional<std::string> stringSetting(const Connection &connection, const char *name) {
  const Json *value = setting(connection, name);
  if (value == nullptr || !value->is_string()) return std::nullopt;
  return value->get<std::string>();
}

}  // namespace

const std::map<std::string, std::optional<std::string>> &isolationEnv() {
  static const std::map<std::string, std::optional<std::string>> value = {
      {"CLAUDE_CODE_DISABLE_CLAUDE_MDS", std::string("1")},
      {"CLAUDE_CODE_DISABLE_AUTO_MEMORY", std::string("1")},
      {"DISABLE_AUTO_COMPACT", std::string("1")},
      // Even with auto-compaction disabled, this caps the capacity Claude reports
      // in rawMaxTokens.
      {"CLAUDE_CODE_AUTO_COMPACT_WINDOW", std::nullopt},
      {"CLAUDE_CODE_ENABLE_AWAY_SUMMARY", std::string("0")},
      {"ENABLE_TOOL_SEARCH", std::string("false")},
      {"CLAUDE_CODE_DISABLE_ADVISOR_TOOL", std::string("1")},
      {"CLAUDE_CODE_DISABLE_NONSTREAMING_FALLBACK", std::string("1")},
      {"CLAUDE_CODE_DISABLE_REFUSAL_FALLBACK", std::string("1")},
      // Raised so opencode's own truncation applies instead.
      {"MAX_MCP_OUTPUT_TOKENS", std::string("200000")},
      // OpenCode changes the system prompt and tools mid-session. Without this,
      // Claude Code replays thinking bound to the old prompt and the API rejects
      // the request.
      {"CLAUDE_CODE_POLISHED_DEWDROP", std::string("drop")},
      // The SDK's default sdk-ts label uses the 5-hour plan limit about 1.8x
      // faster.
      {"CLAUDE_CODE_ENTRYPOINT", std::string("opencode")},
      // Claude Code turns its scratchpad off only for sdk-* entrypoints, so the
      // label above turns it back on; disable it explicitly.
      {"CLAUDE_CODE_DISABLE_ARTIFACT", std::string("1")},
      // Skips OAuth, so the subscription would not be used.
      {"CLAUDE_CODE_SIMPLE", std::nullopt},
      // A shell-level effort override would take precedence over OpenCode's live
      // effort settings.
      {"CLAUDE_CODE_EFFORT_LEVEL", std::nullopt},
      // Caps every OpenCode tool call, which would fail subagents and permission
      // prompts that run longer.
      {"MCP_TOOL_TIMEOUT", std::nullopt},
  };
  return value;
}

std::vector<std::string> configDirs(const std::optional<schema::Json> &value, std::optional<std::string> home) {
  std::vector<std::string> dirs;
  if (!value) return dirs;
  const auto append = [&](const Json &item) {
    if (!item.is_string()) return;
    const std::string text = item.get<std::string>();
    if (text.starts_with("~/")) {
      dirs.push_back(normalizePath(std::filesystem::path(homeDirectory(home)) / text.substr(2)));
    } else {
      dirs.push_back(absolutePath(text));
    }
  };
  if (value->is_array()) {
    for (const auto &item : *value) append(item);
  } else {
    append(*value);
  }
  return dirs;
}

std::map<std::string, std::string> connectionEnv(const Connection &connection, std::optional<std::string> home) {
  std::map<std::string, std::string> env;
  if (const auto baseURL = stringSetting(connection, "baseURL")) env["ANTHROPIC_BASE_URL"] = *baseURL;
  if (const auto apiKey = stringSetting(connection, "apiKey")) env["ANTHROPIC_API_KEY"] = *apiKey;
  if (const auto authToken = stringSetting(connection, "authToken")) env["ANTHROPIC_AUTH_TOKEN"] = *authToken;
  if (const Json *timeout = setting(connection, "headerTimeout"); timeout != nullptr && timeout->is_number())
    env["API_TIMEOUT_MS"] = timeout->dump();
  if (const Json *timeout = setting(connection, "chunkTimeout"); timeout != nullptr && timeout->is_number())
    env["CLAUDE_STREAM_IDLE_TIMEOUT_MS"] = timeout->dump();
  // ClaudeAccounts picks the folder for each request. The login check and model
  // list use the first.
  std::optional<Json> configDir;
  if (const Json *configured = setting(connection, "configDir")) configDir = *configured;
  const auto dirs = configDirs(configDir, home);
  if (!dirs.empty()) env["CLAUDE_CONFIG_DIR"] = dirs.front();
  if (connection.headers && !connection.headers->empty()) {
    std::string headers;
    for (const auto &[name, value] : *connection.headers) {
      if (!headers.empty()) headers += "\n";
      headers += name + ": " + value;
    }
    env["ANTHROPIC_CUSTOM_HEADERS"] = std::move(headers);
  }
  if (connection.body && connection.body->is_object() && !connection.body->empty())
    env["CLAUDE_CODE_EXTRA_BODY"] = connection.body->dump();
  return env;
}

std::map<std::string, std::string> withoutDefaultFolder(const std::map<std::string, std::string> &connection,
                                                        const EnvLookup &env, std::optional<std::string> home) {
  const auto configured = connection.find("CLAUDE_CONFIG_DIR");
  if (configured == connection.end() || configured->second != defaultClaudeFolder(home)) return connection;
  // With the variable already set for opencode, leaving it out would run that
  // folder instead.
  if (env("CLAUDE_CONFIG_DIR").has_value()) return connection;
  auto result = connection;
  result.erase("CLAUDE_CONFIG_DIR");
  return result;
}

}  // namespace lazycode::ai::claude_agent::claude::query_options
