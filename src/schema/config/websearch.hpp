#pragma once

#include <string>
#include <variant>

#include "schema/codec.hpp"
#include "schema/websearch.hpp"

namespace lazycode::schema::config::websearch {

struct Info {
  // "random" or a web search provider ID.
  lazycode::schema::websearch::ID provider;

  bool operator==(const Info &) const = default;
};

// false disables web search, otherwise the settings select it.
using Selection = std::variant<bool, Info>;

}  // namespace lazycode::schema::config::websearch

namespace lazycode::schema {

template <>
struct Codec<config::websearch::Info> {
  static config::websearch::Info decode(const Json &value);
  static Json encode(const config::websearch::Info &value);
};

template <>
struct Codec<config::websearch::Selection> {
  static config::websearch::Selection decode(const Json &value);
  static Json encode(const config::websearch::Selection &value);
};

}  // namespace lazycode::schema
