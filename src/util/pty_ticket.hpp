#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <string>

#include "schema/pty_ticket.hpp"

namespace lazycode::util::pty_ticket {

inline constexpr std::chrono::milliseconds DEFAULT_TTL{60 * 1000};
inline constexpr std::size_t CAPACITY = 10'000;

// A ticket authorizes one upgrade to one target: a PTY, or a client MCP
// connection by client name.
struct Scope {
  std::optional<std::string> ptyID;
  std::optional<std::string> mcpClient;
  std::optional<std::string> directory;
  std::optional<std::string> workspaceID;
};

struct ConsumeInput {
  std::string ticket;
  std::optional<std::string> ptyID;
  std::optional<std::string> mcpClient;
  std::optional<std::string> directory;
  std::optional<std::string> workspaceID;
};

// Tickets are issued once and consumed atomically; a mismatched request leaves
// the ticket intact for its intended target instead of burning it.
class Store {
 public:
  using Clock = std::function<std::chrono::steady_clock::time_point()>;
  explicit Store(std::chrono::milliseconds ttl = DEFAULT_TTL, Clock clock = {});

  schema::pty_ticket::ConnectToken issue(const Scope &input);
  bool consume(const ConsumeInput &input);

 private:
  struct Stored {
    std::string target;
    std::optional<std::string> directory;
    std::optional<std::string> workspaceID;

    bool operator==(const Stored &) const = default;
  };
  struct Entry {
    std::string ticket;
    Stored record;
    std::chrono::steady_clock::time_point expiresAt;
  };

  Stored stored(const Scope &scope) const;
  void dropExpired();

  std::chrono::milliseconds ttl_;
  Clock clock_;
  std::list<Entry> order_;  // newest first
  std::map<std::string, std::list<Entry>::iterator> index_;
};

}  // namespace lazycode::util::pty_ticket
