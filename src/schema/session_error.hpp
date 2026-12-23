#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::session_error {

// The stable public identifier of the error envelope.
inline constexpr std::string_view identifier = "Session.StructuredError";

struct Error {
  std::string type;
  std::string message;
  std::optional<int64_t> status;
  struct Response {
    std::string body;

    bool operator==(const Response &) const = default;
  };
  std::optional<Response> response;
  // How long the provider asked to wait before trying again, counted from
  // when the failure was recorded.
  std::optional<int64_t> retryAfterMs;

  bool operator==(const Error &) const = default;
};

}  // namespace lazycode::schema::session_error

namespace lazycode::schema {

template <>
struct Codec<session_error::Error> {
  static session_error::Error decode(const Json &value);
  static Json encode(const session_error::Error &value);
};

}  // namespace lazycode::schema
