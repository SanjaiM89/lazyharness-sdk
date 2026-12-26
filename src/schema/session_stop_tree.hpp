#pragma once

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "schema/session_errors.hpp"
#include "schema/session_id.hpp"
#include "schema/session_message.hpp"
#include "util/result.hpp"

namespace lazycode::schema::session_stop_tree {

using SessionID = session_id::SessionID;

struct InboxItem {
  session_message::ID id;
};

struct ListedSession {
  SessionID id;

  bool operator==(const ListedSession &) const = default;
};

struct ListResult {
  std::vector<ListedSession> data;
};

// The Session service methods stop-tree reads. Inbox failures are swallowed
// (upstream `orElseSucceed(() => [])`); cancel failures are ignored.
struct Sessions {
  std::function<Result<std::vector<InboxItem>, std::string>(const SessionID &sessionID)> inbox;
  std::function<Result<void, std::string>(const SessionID &sessionID, const session_message::ID &inboxID)>
      cancelInbox;
  std::function<ListResult(const SessionID &sessionID, int limit)> list;
  std::function<void(const SessionID &sessionID)> interrupt;
  // Session.NotFoundError is swallowed like upstream `catchTag`; other errors
  // are not representable here (the service waits without expected errors).
  std::function<Result<void, session_errors::NotFoundError>(const SessionID &sessionID)> wait;
  std::function<std::set<SessionID>()> active;
};

struct Jobs {
  // Every stop-tree cancellation is quiet so late settlement notifications
  // cannot revive a child whose stopping mark is gone.
  std::function<void(const SessionID &sessionID, bool quiet)> cancelSession;
};

struct Interface {
  std::function<void(const SessionID &sessionID)> cancelPendingInbox;
  std::function<void(const SessionID &sessionID)> stopTree;
};

// Builds the stop helpers. The returned callbacks are synchronous and assume
// the supplied services complete immediately; Effect service wiring remains
// the runtime layer.
Interface make(Sessions sessions, Jobs jobs);

}  // namespace lazycode::schema::session_stop_tree
