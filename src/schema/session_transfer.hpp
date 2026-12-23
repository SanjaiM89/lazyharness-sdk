#pragma once

#include <vector>

#include "schema/codec.hpp"
#include "schema/session.hpp"
#include "schema/session_message.hpp"

namespace lazycode::schema::session_transfer {

struct Data {
  session::Info info;
  std::vector<session_message::Info> messages;

  bool operator==(const Data &) const = default;
};

}  // namespace lazycode::schema::session_transfer

namespace lazycode::schema {

template <>
struct Codec<session_transfer::Data> {
  static session_transfer::Data decode(const Json &value);
  static Json encode(const session_transfer::Data &value);
};

}  // namespace lazycode::schema
