#pragma once

#include <optional>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::config_command_v1 {

struct Info {
  std::string template_;
  std::optional<std::string> description;
  std::optional<std::string> agent;
  std::optional<std::string> model;
  std::optional<std::string> variant;
  std::optional<bool> subtask;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config_command_v1

namespace lazycode::schema {

template <>
struct Codec<config_command_v1::Info> {
  static config_command_v1::Info decode(const Json &value);
  static Json encode(const config_command_v1::Info &value);
};

}  // namespace lazycode::schema
