#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::config::model {

// "providerID/modelID" or "providerID/modelID#variant".
using Short = std::string;
bool isValidShort(std::string_view value);

struct Selection {
  std::string providerID;
  std::string model;
  std::optional<std::string> variant;

  bool operator==(const Selection &) const = default;
};

// Throws std::invalid_argument on a malformed reference.
Selection parseShort(const std::string &input);

}  // namespace lazycode::schema::config::model

namespace lazycode::schema {

template <>
struct Codec<config::model::Selection> {
  static config::model::Selection decode(const Json &value);
  static Json encode(const config::model::Selection &value);
};

}  // namespace lazycode::schema
