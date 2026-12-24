#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>

namespace lazycode::server::pairing {

inline constexpr int64_t TTL_SECONDS = 5 * 60;
inline constexpr std::size_t CAPACITY = 1000;

struct IssuedCode {
  std::string code;
  int64_t expires_in = TTL_SECONDS;
};

// Short-lived one-time pairing codes. Codes are 16 random bytes encoded as
// base64url without padding; consuming removes the code.
class ServerPairing {
 public:
  using Clock = std::chrono::steady_clock;

  ServerPairing() = default;
  explicit ServerPairing(Clock::duration ttl, std::size_t capacity = CAPACITY);

  IssuedCode issue();
  bool consume(const std::string &code);

 private:
  void prune(Clock::time_point now);

  Clock::duration ttl_ = std::chrono::seconds(TTL_SECONDS);
  std::size_t capacity_ = CAPACITY;
  mutable std::mutex mutex_;
  std::map<std::string, Clock::time_point> codes_;
};

}  // namespace lazycode::server::pairing
