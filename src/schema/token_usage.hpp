#pragma once

#include "schema/codec.hpp"

namespace lazycode::schema::token_usage {

struct Info {
  double input = 0;
  double output = 0;
  double reasoning = 0;
  struct Cache {
    double read = 0;
    double write = 0;

    bool operator==(const Cache &) const = default;
  } cache;

  bool operator==(const Info &) const = default;
};

double total(const Info &tokens);

}  // namespace lazycode::schema::token_usage

namespace lazycode::schema {

template <>
struct Codec<token_usage::Info> {
  static token_usage::Info decode(const Json &value);
  static Json encode(const token_usage::Info &value);
};

}  // namespace lazycode::schema
