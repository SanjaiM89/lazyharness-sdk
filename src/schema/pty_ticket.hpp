#pragma once

#include <cstdint>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::pty_ticket {

struct ConnectToken {
  std::string ticket;
  int64_t expires_in = 0;

  bool operator==(const ConnectToken &) const = default;
};

}  // namespace lazycode::schema::pty_ticket

namespace lazycode::schema {

template <>
struct Codec<pty_ticket::ConnectToken> {
  static pty_ticket::ConnectToken decode(const Json &value);
  static Json encode(const pty_ticket::ConnectToken &value);
};

}  // namespace lazycode::schema
