#include "schema/session_stop_tree.hpp"

#include <memory>
#include <utility>

#include "schema/codemode_agents.hpp"

namespace lazycode::schema::session_stop_tree {

namespace {

struct UnmarkKnownChildren {
  std::vector<ListedSession> children;
  ~UnmarkKnownChildren() {
    for (const ListedSession &item : children) codemode_agents::unmarkStopping(item.id);
  }
};

struct UnmarkSession {
  SessionID sessionID;
  ~UnmarkSession() { codemode_agents::unmarkStopping(sessionID); }
};

class StopTreeImpl {
 public:
  StopTreeImpl(Sessions sessions, Jobs jobs) : sessions_(std::move(sessions)), jobs_(std::move(jobs)) {}

  void cancelPendingInbox(const SessionID &sessionID) {
    for (const InboxItem &item : pendingInbox(sessionID)) {
      if (sessions_.cancelInbox) (void)sessions_.cancelInbox(sessionID, item.id);
    }
  }

  void stopTree(const SessionID &sessionID) {
    codemode_agents::markStopping(sessionID);
    UnmarkSession unmark{sessionID};
    std::set<SessionID> stoppedChildren;
    while (true) {
      cancelPendingInbox(sessionID);
      const auto knownChildren =
          sessions_.list ? sessions_.list(sessionID, 1000).data : std::vector<ListedSession>{};
      for (const ListedSession &item : knownChildren) codemode_agents::markStopping(item.id);

      {
        UnmarkKnownChildren unmarkKnown{knownChildren};
        if (jobs_.cancelSession) jobs_.cancelSession(sessionID, true);
        if (sessions_.interrupt) sessions_.interrupt(sessionID);
        if (sessions_.wait) (void)sessions_.wait(sessionID);
        if (jobs_.cancelSession) jobs_.cancelSession(sessionID, true);
        const auto children =
            sessions_.list ? sessions_.list(sessionID, 1000).data : std::vector<ListedSession>{};
        for (const ListedSession &item : children) {
          stoppedChildren.insert(item.id);
          stopTree(item.id);
        }
      }

      const auto remainingInbox = pendingInbox(sessionID);
      const std::set<SessionID> activeSessions =
          sessions_.active ? sessions_.active() : std::set<SessionID>{};
      const bool stillActive = activeSessions.contains(sessionID);
      const auto nextChildren =
          sessions_.list ? sessions_.list(sessionID, 1000).data : std::vector<ListedSession>{};
      bool hasNewChild = false;
      for (const ListedSession &item : nextChildren) {
        if (!stoppedChildren.contains(item.id)) {
          hasNewChild = true;
          break;
        }
      }
      if (remainingInbox.empty() && !stillActive && !hasNewChild) return;
    }
  }

 private:
  std::vector<InboxItem> pendingInbox(const SessionID &sessionID) {
    if (!sessions_.inbox) return {};
    auto pending = sessions_.inbox(sessionID);
    if (!pending.hasValue()) return {};
    return std::move(pending.value());
  }

  Sessions sessions_;
  Jobs jobs_;
};

}  // namespace

Interface make(Sessions sessions, Jobs jobs) {
  auto impl = std::make_shared<StopTreeImpl>(std::move(sessions), std::move(jobs));
  return Interface{
      .cancelPendingInbox = [impl](const SessionID &sessionID) { impl->cancelPendingInbox(sessionID); },
      .stopTree = [impl](const SessionID &sessionID) { impl->stopTree(sessionID); },
  };
}

}  // namespace lazycode::schema::session_stop_tree
