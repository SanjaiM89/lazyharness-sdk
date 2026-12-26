#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <variant>

#include "protocol/errors.hpp"
#include "util/logging.hpp"

namespace lazycode::server::middleware::schema_error {

inline constexpr std::size_t REASON_LIMIT = 1024;

// Effect's error.cause.message, truncated to 1024 UTF-16 code units with a
// suffix naming how many code units were dropped.
std::string truncateReason(std::string_view reason);

// The group/endpoint coordinates supplied by Effect's HttpApiMiddleware.
struct EndpointContext {
  std::string group;
  std::string endpoint;
  std::string method;
  std::string path;
};

struct Input {
  // Error kind: response encoding uses "Body"/"ResponseHeaders"; request
  // decoding uses "Params", "Headers", "Query" or "Payload".
  std::string kind;
  std::string message;
};

// Response encoding failed: answer directly with HTTP 500 and an UnknownError
// carrying a log reference so every endpoint's contract stays unchanged.
struct EncodedFailure {
  protocol::UnknownError error;
  util::logging::Record log;
};

// Request decoding failed: log a warning and fail with InvalidRequestError.
struct RejectedRequest {
  protocol::InvalidRequestError error;
  util::logging::Record log;
};

using Outcome = std::variant<EncodedFailure, RejectedRequest>;

// Returns the `err_`-prefixed reference; empty uses crypto.randomUUID().
using RefFactory = std::function<std::string()>;

Outcome transform(const Input &input, const EndpointContext &context, RefFactory makeRef = {});

}  // namespace lazycode::server::middleware::schema_error
