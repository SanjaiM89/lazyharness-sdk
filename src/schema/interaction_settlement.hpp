#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "schema/form.hpp"
#include "schema/permission.hpp"
#include "schema/session_id.hpp"
#include "util/result.hpp"

namespace lazycode::schema::interaction_settlement {

// Injectable view of the Form service methods used while settling a session.
struct Forms {
  std::function<Result<std::vector<form::Info>, std::string>(const session_id::SessionID &)> list;
  std::function<Result<void, std::string>(const form::ID &)> cancel;
};

// Injectable view of the Permission service methods used while settling a
// session. ReplyInput mirrors upstream's permission reply input; settlement
// always sends reject with no message.
struct Permission {
  struct ReplyInput {
    permission::ID requestID;
    permission::Reply reply;
    std::optional<std::string> message;

    bool operator==(const ReplyInput &) const = default;
  };

  std::function<Result<std::vector<permission::Request>, std::string>(const session_id::SessionID &)> forSession;
  std::function<Result<void, std::string>(const ReplyInput &)> reply;
};

struct Input {
  session_id::SessionID sessionID;
  std::optional<Forms> forms;
  std::optional<Permission> permission;
};

// Cancels every pending form for the session and rejects every pending
// permission request. Per-item cancel/reply failures are ignored; lookup
// failures are returned and stop settlement at that point.
Result<void, std::string> settle(const Input &input);

}  // namespace lazycode::schema::interaction_settlement
