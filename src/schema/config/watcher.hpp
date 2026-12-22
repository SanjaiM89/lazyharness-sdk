#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::config::watcher {

struct Info {
  std::optional<std::vector<std::string>> ignore;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config::watcher

namespace lazycode::schema {

template <>
struct Codec<config::watcher::Info> {
  static config::watcher::Info decode(const Json &value);
  static Json encode(const config::watcher::Info &value);
};

}  // namespace lazycode::schema
