#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::command {

struct Info {
  std::string name;
  std::optional<std::string> description;

  bool operator==(const Info &) const = default;
};

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::command

namespace lazycode::schema {

template <>
struct Codec<command::Info> {
  static command::Info decode(const Json &value);
  static Json encode(const command::Info &value);
};

}  // namespace lazycode::schema
