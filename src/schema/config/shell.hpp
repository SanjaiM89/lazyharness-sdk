#pragma once

#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::config::shell {

struct Option {
  std::string path;
  std::string name;
  bool acceptable = false;

  bool operator==(const Option &) const = default;
};

}  // namespace lazycode::schema::config::shell

namespace lazycode::schema {

template <>
struct Codec<config::shell::Option> {
  static config::shell::Option decode(const Json &value);
  static Json encode(const config::shell::Option &value);
};

}  // namespace lazycode::schema
