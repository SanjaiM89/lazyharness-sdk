#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>

#include "schema/codec.hpp"

namespace lazycode::schema::config::compaction {

struct Keep {
  std::optional<int64_t> tokens;

  bool operator==(const Keep &) const = default;
};

// A share of the model's window such as "20%" or "12.5%", from 1% up to but
// not including 100%.
using Percent = std::string;
bool isValidPercent(std::string_view value);

// A Percent or a token count.
using Buffer = std::variant<Percent, int64_t>;

struct Info {
  std::optional<bool> auto_;
  std::optional<bool> background;
  std::optional<Keep> keep;
  std::optional<Buffer> buffer;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config::compaction

namespace lazycode::schema {

template <>
struct Codec<config::compaction::Keep> {
  static config::compaction::Keep decode(const Json &value);
  static Json encode(const config::compaction::Keep &value);
};

template <>
struct Codec<config::compaction::Buffer> {
  static config::compaction::Buffer decode(const Json &value);
  static Json encode(const config::compaction::Buffer &value);
};

template <>
struct Codec<config::compaction::Info> {
  static config::compaction::Info decode(const Json &value);
  static Json encode(const config::compaction::Info &value);
};

}  // namespace lazycode::schema
