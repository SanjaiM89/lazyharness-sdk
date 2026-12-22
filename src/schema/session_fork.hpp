#pragma once

#include <string>
#include <variant>

#include "schema/codec.hpp"
#include "schema/session_message.hpp"

namespace lazycode::schema::session_fork {

struct Before {
  session_message::ID messageID;

  bool operator==(const Before &) const = default;
};

struct Through {
  session_message::ID messageID;

  bool operator==(const Through &) const = default;
};

using Boundary = std::variant<Before, Through>;

}  // namespace lazycode::schema::session_fork

namespace lazycode::schema {

template <>
struct Codec<session_fork::Boundary> {
  static session_fork::Boundary decode(const Json &value);
  static Json encode(const session_fork::Boundary &value);
};

}  // namespace lazycode::schema
