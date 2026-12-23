#pragma once

#include <string_view>

#include "protocol/errors.hpp"

namespace lazycode::protocol::middleware {

// The server's authorization middleware: a refusal is an UnauthorizedError.
struct Authorization {
  static constexpr std::string_view service = "@opencode/HttpApiAuthorization";
  using Error = lazycode::protocol::UnauthorizedError;
};

}  // namespace lazycode::protocol::middleware
