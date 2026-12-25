#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/mcp.hpp"

namespace lazycode::schema::mcp_resilience {

struct Retry {
  int failures = 0;
  double retryAt = 0;

  bool operator==(const Retry &) const = default;
};

// Reconnect backoff: 1s, 2s, 4s, 8s, then capped at 10s with unlimited
// attempts.
Retry nextRetry(const std::optional<Retry> &previous, double now);

// Cold-start backoff for a server that never connected: 2s, 8s, 32s, 128s,
// 512s, 2048s; afterwards no more retries.
std::optional<Retry> nextColdStartRetry(const std::optional<Retry> &previous, double now);

inline constexpr const char *SAVED_PREFIX = "mcp/tools/";
inline constexpr double SAVED_TTL_MS = 30.0 * 24 * 60 * 60 * 1000;

struct SavedTool {
  std::string name;
  std::optional<std::string> title;
  std::optional<std::string> description;
  Json inputSchema;
  std::optional<Json> outputSchema;
  std::optional<Json> annotations;
  std::optional<Json> execution;
  std::optional<Json> meta;

  bool operator==(const SavedTool &) const = default;
};

struct Saved {
  double updated = 0;
  std::optional<std::string> instructions;
  std::vector<Json> skills;
  std::vector<SavedTool> tools;

  bool operator==(const Saved &) const = default;
};

struct SavedKeyInput {
  std::optional<std::string> workspaceID;
  mcp::ServerConfig config;
  std::optional<std::string> credential;
  std::optional<std::string> cwd;
};

// Cache key for a server's saved tool listing. Hashes only fields that can
// change which tools or instructions are returned, leaving out app version,
// timeouts, protocol, OAuth transport settings and identity.
std::string savedKey(const SavedKeyInput &input);

std::optional<Saved> decodeSaved(const Json &value);
Json encodeSaved(const Saved &value);

}  // namespace lazycode::schema::mcp_resilience
