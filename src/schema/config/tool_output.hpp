#pragma once

#include <cstdint>
#include <optional>

#include "schema/codec.hpp"

namespace lazycode::schema::config::tool_output {

struct Info {
  std::optional<int64_t> max_lines;
  std::optional<int64_t> max_bytes;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config::tool_output

namespace lazycode::schema {

template <>
struct Codec<config::tool_output::Info> {
  static config::tool_output::Info decode(const Json &value);
  static Json encode(const config::tool_output::Info &value);
};

}  // namespace lazycode::schema
