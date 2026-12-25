#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::error {

struct Failure {
  std::string message;
  bool limited = false;
  // How long until the refused usage window resets, when Claude Code reported one.
  std::optional<int64_t> retryAfterMs;
  // The rejected usage window Claude Code reported, as JSON, so callers can read
  // it without parsing the message.
  std::optional<std::string> body;

  bool operator==(const Failure &) const = default;
};

struct Options {
  // Injecting the clock and formatter keeps reset text and waits deterministic.
  std::function<int64_t()> now = nullptr;
  std::function<std::string(int64_t)> formatLocal = nullptr;
};

int64_t defaultNowMillis();
std::string defaultFormatLocal(int64_t epochMillis);

// Keeps request-local diagnostics until the terminal result. A usage warning
// alone is not a failed request, and Claude Code owns any retries before this
// result. Each call consumes one SDK message and returns a failure when the
// terminal result reports one.
class Driver {
 public:
  explicit Driver(Options options = {});

  std::optional<Failure> operator()(const schema::Json &message);

 private:
  Options options_;
  std::optional<std::string> code_;
  std::optional<schema::Json> rejected_;
};

Driver make(Options options = {});

}  // namespace lazycode::ai::claude_agent::error
