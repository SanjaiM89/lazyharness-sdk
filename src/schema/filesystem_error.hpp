#pragma once

#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::filesystem_error {

// The location's environment cannot serve filesystem operations, such as a bare
// Location with no execution plane.
struct UnavailableError {
  static constexpr std::string_view type = "FileSystem.UnavailableError";

  std::string message;

  bool operator==(const UnavailableError &) const = default;
};

}  // namespace lazycode::schema::filesystem_error

namespace lazycode::schema {

template <>
struct Codec<filesystem_error::UnavailableError> {
  static filesystem_error::UnavailableError decode(const Json &value);
  static Json encode(const filesystem_error::UnavailableError &value);
};

}  // namespace lazycode::schema
