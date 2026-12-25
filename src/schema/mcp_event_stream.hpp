#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::mcp_event_stream {

// A dropped event stream or list-change listener reopens after a delay growing
// from one second to about thirty seconds, jittered so connections that broke
// together do not all reopen at the same moment.
int64_t reopenBaseDelayMs(uint64_t attempt);

class Reopen {
 public:
  using Random = std::function<double()>;

  // `random` returns a jitter factor; the default is uniform in [0.8, 1.2].
  explicit Reopen(Random random = {});
  int64_t nextDelayMs();
  void reset();
  [[nodiscard]] uint64_t attempt() const { return attempt_; }

 private:
  Random random_;
  uint64_t attempt_ = 0;
};

// The server refused the subscription, as for an unknown event type, bad
// arguments or missing access.
struct EventStreamRejectedError {
  static constexpr std::string_view type = "MCP.EventStreamRejectedError";

  std::string server;
  int64_t code = 0;
  std::string message;

  bool operator==(const EventStreamRejectedError &) const = default;
};

// The server ended the subscription, as when access was revoked or the event
// type was removed or changed.
struct EventStreamTerminatedError {
  static constexpr std::string_view type = "MCP.EventStreamTerminatedError";

  std::string server;
  int64_t code = 0;
  std::string message;
  std::optional<Json> data;

  bool operator==(const EventStreamTerminatedError &) const = default;
};

}  // namespace lazycode::schema::mcp_event_stream

namespace lazycode::schema {

template <>
struct Codec<mcp_event_stream::EventStreamRejectedError> {
  static mcp_event_stream::EventStreamRejectedError decode(const Json &value);
  static Json encode(const mcp_event_stream::EventStreamRejectedError &value);
};

template <>
struct Codec<mcp_event_stream::EventStreamTerminatedError> {
  static mcp_event_stream::EventStreamTerminatedError decode(const Json &value);
  static Json encode(const mcp_event_stream::EventStreamTerminatedError &value);
};

}  // namespace lazycode::schema
