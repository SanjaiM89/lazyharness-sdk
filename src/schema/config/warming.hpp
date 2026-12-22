#pragma once

#include <optional>
#include <string>
#include <variant>

#include "schema/codec.hpp"

namespace lazycode::schema::config::warming {

struct Info {
  // Prompt sent for keep-alive requests.
  std::optional<std::string> prompt;
  // "auto" or a duration string.
  std::optional<std::string> interval;
  std::optional<std::string> duration;

  bool operator==(const Info &) const = default;
};

using Warming = std::variant<bool, Info>;

}  // namespace lazycode::schema::config::warming

namespace lazycode::schema {

template <>
struct Codec<config::warming::Info> {
  static config::warming::Info decode(const Json &value);
  static Json encode(const config::warming::Info &value);
};

template <>
struct Codec<config::warming::Warming> {
  static config::warming::Warming decode(const Json &value);
  static Json encode(const config::warming::Warming &value);
};

}  // namespace lazycode::schema
