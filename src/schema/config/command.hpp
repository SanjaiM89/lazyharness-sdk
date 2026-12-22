#pragma once

#include <optional>
#include <string>

#include "schema/codec.hpp"
#include "schema/config/model.hpp"

namespace lazycode::schema::config::command {

struct Info {
  std::string template_;
  std::optional<std::string> description;
  std::optional<std::string> agent;
  std::optional<config::model::Selection> model;
  std::optional<bool> subagent;
  // Deprecated alias for subagent.
  std::optional<bool> subtask;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config::command

namespace lazycode::schema {

template <>
struct Codec<config::command::Info> {
  static config::command::Info decode(const Json &value);
  static Json encode(const config::command::Info &value);
};

}  // namespace lazycode::schema
