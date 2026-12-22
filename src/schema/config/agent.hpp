#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "schema/agent.hpp"
#include "schema/codec.hpp"
#include "schema/config/model.hpp"
#include "schema/config/provider.hpp"
#include "schema/permission.hpp"

namespace lazycode::schema::config::agent {

struct Info {
  std::optional<config::model::Selection> model;
  std::optional<config::provider::Request> request;
  std::optional<std::string> system;
  std::optional<std::string> description;
  std::optional<lazycode::schema::agent::Mode> mode;
  std::optional<bool> hidden;
  // An unsupported color, such as a V1 theme name, decodes to absent instead
  // of dropping the whole agent.
  std::optional<std::string> color;
  std::optional<int64_t> steps;
  std::optional<bool> disabled;
  std::optional<permission::Ruleset> permissions;

  bool operator==(const Info &) const = default;
};

bool isValidColor(std::string_view value);

}  // namespace lazycode::schema::config::agent

namespace lazycode::schema {

template <>
struct Codec<config::agent::Info> {
  static config::agent::Info decode(const Json &value);
  static Json encode(const config::agent::Info &value);
};

}  // namespace lazycode::schema
