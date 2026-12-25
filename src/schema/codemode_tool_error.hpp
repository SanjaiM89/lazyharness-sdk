#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::codemode {

// Tool failure reported as `ToolFailure`.
struct ToolError {
  static constexpr std::string_view type = "ToolError";

  std::string message;
  std::optional<Json> cause;

  bool operator==(const ToolError &) const = default;
};

// Creates a tool failure with an optional underlying cause.
ToolError toolError(std::string message);
ToolError toolError(std::string message, Json cause);

}  // namespace lazycode::schema::codemode

namespace lazycode::schema {

template <>
struct Codec<codemode::ToolError> {
  static codemode::ToolError decode(const Json &value);
  static Json encode(const codemode::ToolError &value);
};

}  // namespace lazycode::schema
