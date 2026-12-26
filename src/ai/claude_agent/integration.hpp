#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "ai/claude_agent/claude/probe.hpp"
#include "schema/connection.hpp"
#include "schema/integration.hpp"
#include "schema/provider.hpp"

namespace lazycode::ai::claude_agent::integration {

inline constexpr std::string_view METHOD_ID = "claude-login";
inline constexpr std::string_view integrationName = "Claude Agent";
inline constexpr std::string_view providerID = lazycode::schema::provider::ids::claudeAgent;
inline constexpr std::string_view methodLabel = "Claude Agent";
inline constexpr std::string_view setupURL = "https://code.claude.com/docs/en/setup";

// ClaudeStatus.State, narrowed to the fields `problem` reads.
struct Checking {};

struct Missing {};

struct Failed {
  std::string message;

  bool operator==(const Failed &) const = default;
};

struct Ready {
  claude::probe::AccountInfo account;
  std::optional<std::string> configDir;

  bool operator==(const Ready &) const = default;
};

using State = std::variant<Checking, Missing, Failed, Ready>;

// The external integration method registered for Claude Agent.
lazycode::schema::integration::ExternalMethod method();

// The problem reported for the active connection: needs_auth with an install
// hint when Claude Code is missing, with the probe's message when the check
// failed, or with the login hint when Claude Code is not logged in. `windows`
// selects the PowerShell login hint (upstream reads process.platform).
std::optional<lazycode::schema::connection::Status> problem(const State &state, bool windows = false);

}  // namespace lazycode::ai::claude_agent::integration
