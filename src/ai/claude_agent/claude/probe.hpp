#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::claude::probe {

// Older binaries silently ignore verbatimPrompts and can interpret user text as
// Claude commands.
inline constexpr const char *MINIMUM_VERSION = "2.1.248";
// Older binaries do not support summary-only context usage.
inline constexpr const char *CONTEXT_DISCOVERY_VERSION = "2.1.257";

struct AccountInfo {
  std::optional<std::string> tokenSource;
  std::optional<std::string> apiKeySource;
  std::optional<std::string> apiProvider;
  std::optional<std::string> subscriptionType;

  bool operator==(const AccountInfo &) const = default;
};

// Compares release numbers like 2.1.248. A pre-release or build suffix is
// ignored.
bool atLeast(const std::string &version, const std::string &minimum);

// Returns the compatibility error message (including the update hint), or
// nullopt when the version is recent enough.
std::optional<std::string> versionError(const std::optional<std::string> &version);

bool supportsContext(const std::optional<std::string> &version);

// Validates a get_context_usage summary response and returns rawMaxTokens.
// Throws std::runtime_error when the response has no valid context window.
std::int64_t contextWindow(const schema::Json &usage);

bool isLoggedIn(const AccountInfo &account);

std::string loginMessage(const std::optional<std::string> &configDir, bool windows = false);

}  // namespace lazycode::ai::claude_agent::claude::probe
