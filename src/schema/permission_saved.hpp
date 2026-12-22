#pragma once

#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::permission_saved {

// A "psv_" prefixed saved permission identifier.
using ID = std::string;

bool isValidID(std::string_view value);
ID createID();

}  // namespace lazycode::schema::permission_saved

namespace lazycode::schema::permission_saved {

// Epoch milliseconds.
using DateTimeUtcFromMillis = double;

struct Info {
  ID id;
  std::string projectID;
  std::string action;
  std::string resource;
  struct Time {
    DateTimeUtcFromMillis created = 0;
    DateTimeUtcFromMillis updated = 0;

    bool operator==(const Time &) const = default;
  } time;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::permission_saved

namespace lazycode::schema {

template <>
struct Codec<permission_saved::Info> {
  static permission_saved::Info decode(const Json &value);
  static Json encode(const permission_saved::Info &value);
};

}  // namespace lazycode::schema
