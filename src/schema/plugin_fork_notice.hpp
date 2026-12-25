#pragma once

#include <string>
#include <string_view>

#include "schema/session_id.hpp"
#include "schema/session_message.hpp"

namespace lazycode::schema::plugin_fork_notice {

const std::string &notice();

struct Synthetic {
  session_id::SessionID sessionID;
  session_message::ID id;
  std::string text;
  std::string description;
  bool resume = false;

  bool operator==(const Synthetic &) const = default;
};

// Builds the synthetic message queued by the fork hook for a forked session.
Synthetic synthetic(const session_id::SessionID &sessionID);

}  // namespace lazycode::schema::plugin_fork_notice
