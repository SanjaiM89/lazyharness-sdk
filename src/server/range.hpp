#pragma once

#include <cstddef>
#include <optional>
#include <string_view>
#include <variant>

namespace lazycode::server::byte_range {

struct ByteRange {
  std::size_t start = 0;
  // Inclusive.
  std::size_t end = 0;

  bool operator==(const ByteRange &) const = default;
};

// The requested range cannot be satisfied for the body size.
struct Unsatisfiable {
  bool operator==(const Unsatisfiable &) const = default;
};

// Parses a single `bytes=` range of a `size`-byte body.
// `std::nullopt` means serve the whole body.
using Parsed = std::optional<std::variant<ByteRange, Unsatisfiable>>;

Parsed parse(const std::optional<std::string_view> &header, std::size_t size);

}  // namespace lazycode::server::byte_range
