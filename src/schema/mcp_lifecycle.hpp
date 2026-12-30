#pragma once

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/mcp_resilience.hpp"

namespace lazycode::schema::mcp_lifecycle {

// One-shot signal shared by every copy of a Starting phase. Opening it
// releases startup waits that would otherwise outlive an ended attempt.
class Latch {
 public:
  Latch() : state_(std::make_shared<State>()) {}

  void openUnsafe() const { state_->open.store(true, std::memory_order_seq_cst); }
  bool isOpen() const { return state_->open.load(std::memory_order_seq_cst); }
  bool operator==(const Latch &other) const { return state_ == other.state_; }

 private:
  struct State {
    std::atomic<bool> open{false};
  };
  std::shared_ptr<State> state_;
};

struct Retained {
  std::vector<mcp_resilience::SavedTool> tools;
  std::optional<std::string> instructions;
  std::vector<Json> skills;

  bool operator==(const Retained &) const = default;
};

struct Starting {
  double started = 0;
  Latch settled;
  std::optional<Retained> retained;
  std::optional<mcp_resilience::Retry> retry;

  bool operator==(const Starting &) const = default;
};

struct Idle {
  std::optional<Retained> retained;

  bool operator==(const Idle &) const = default;
};

struct Disabled {
  bool operator==(const Disabled &) const = default;
};

struct NeedsAuth {
  std::string error;
  std::optional<Retained> retained;

  bool operator==(const NeedsAuth &) const = default;
};

struct Failed {
  std::string error;
  std::optional<Retained> retained;
  std::optional<mcp_resilience::Retry> retry;

  bool operator==(const Failed &) const = default;
};

// Invalid combinations are unrepresentable: Disabled carries no retained data
// or retry backoff, Idle and NeedsAuth carry no retry backoff, and Failed owns
// its error alongside optional retained data and retry backoff.
using Phase = std::variant<Starting, Idle, Disabled, NeedsAuth, Failed>;

struct Connecting {
  double started = 0;
  Latch settled;

  bool operator==(const Connecting &) const = default;
};

struct Settled {
  bool operator==(const Settled &) const = default;
};

struct Retain {
  std::optional<Retained> retained;

  bool operator==(const Retain &) const = default;
};

struct Reset {
  std::optional<Retained> retained;

  bool operator==(const Reset &) const = default;
};

using Transition = std::variant<Connecting, Settled, Retain, Reset, Disabled, NeedsAuth, Failed>;

struct OfflineStatus {
  std::string status;
  std::optional<std::string> error;

  bool operator==(const OfflineStatus &) const = default;
};

Phase next(const Phase &phase, const Transition &transition);

// Leaving an attempt opens its latch so nobody waits out the startup window
// for an attempt that already ended.
void settle(const Phase &phase);

std::optional<Starting> starting(const Phase &phase);
bool disabled(const Phase &phase);
bool needsAuth(const Phase &phase);
std::optional<Retained> retained(const Phase &phase);
std::optional<mcp_resilience::Retry> retry(const Phase &phase);
OfflineStatus offline(const Phase &phase);
std::string unavailable(const std::string &server, const Phase &phase);

}  // namespace lazycode::schema::mcp_lifecycle
