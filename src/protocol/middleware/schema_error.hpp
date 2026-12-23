#pragma once

#include <string_view>

#include "protocol/errors.hpp"

namespace lazycode::protocol::middleware {

// Turns a schema decoding failure into an InvalidRequestError.
struct SchemaErrorMiddleware {
  static constexpr std::string_view service = "@opencode/HttpApiSchemaError";
  using Error = lazycode::protocol::InvalidRequestError;
};

}  // namespace lazycode::protocol::middleware
