#pragma once

#include <cstdint>
#include <functional>
#include <string_view>

namespace lazycode::util::server_handoff {

// The process daemon's ticket lifetime; a Code Mode handoff lasts as long as the ticket it replaces.
inline constexpr std::int64_t TTL_MS = 120'000;

// The error a Code Mode script reports when a server handoff refuses to start it.
inline constexpr std::string_view REFUSED =
    "The server is restarting, so this Code Mode script was not started. Run it again after the restart.";

struct Options {
  std::int64_t ttlMs = TTL_MS;
  std::function<std::int64_t()> now;
};

class Handoff {
 public:
  explicit Handoff(Options options = {});

  // Starts a handoff whose signal stays active until it expires or is cleared.
  void begin();
  void clear();
  bool active() const;

 private:
  std::int64_t ttlMs_;
  std::function<std::int64_t()> now_;
  std::int64_t expiresAt_ = 0;
};

Handoff make(Options options = {});

}  // namespace lazycode::util::server_handoff
