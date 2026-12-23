#pragma once

#include <optional>
#include <string>
#include <vector>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// Query of the session message list: page size, order, cursor and type filter.
struct SessionMessagesQuery {
  std::optional<int> limit;
  std::optional<std::string> order;
  std::optional<std::string> cursor;
  std::optional<std::string> type;

  bool operator==(const SessionMessagesQuery &) const = default;
};

// Every message type the filter accepts, in upstream order.
const std::vector<std::string> &messageTypes();

// server.message: experimental message routes.
Group makeMessageGroup();

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::groups::SessionMessagesQuery> {
  static lazycode::protocol::groups::SessionMessagesQuery decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::SessionMessagesQuery &value);
};

}  // namespace lazycode::schema
