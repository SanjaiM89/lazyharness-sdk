#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "schema/codemode_agents.hpp"
#include "schema/session_stop_tree.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::session_stop_tree;

namespace {

struct Harness {
  std::set<std::string> activeSessions;
  std::map<std::string, std::vector<InboxItem>> inboxes;
  std::map<std::string, std::vector<ListedSession>> children;
  std::vector<std::string> events;
  std::vector<std::pair<std::string, std::string>> cancelledInbox;
  std::vector<std::string> stoppingMarks;

  Sessions sessions() {
    return Sessions{
        .inbox =
            [this](const std::string &sessionID) -> lazycode::Result<std::vector<InboxItem>, std::string> {
              events.push_back("inbox:" + sessionID);
              const auto found = inboxes.find(sessionID);
              if (found == inboxes.end()) return lazycode::Result<std::vector<InboxItem>, std::string>::ok({});
              return lazycode::Result<std::vector<InboxItem>, std::string>::ok(found->second);
            },
        .cancelInbox =
            [this](const std::string &sessionID,
                   const std::string &inboxID) -> lazycode::Result<void, std::string> {
              events.push_back("cancelInbox:" + sessionID + ":" + inboxID);
              cancelledInbox.emplace_back(sessionID, inboxID);
              auto &items = inboxes[sessionID];
              for (auto it = items.begin(); it != items.end(); ++it) {
                if (it->id == inboxID) {
                  items.erase(it);
                  break;
                }
              }
              return lazycode::Result<void, std::string>::ok();
            },
        .list =
            [this](const std::string &sessionID, int limit) {
              events.push_back("list:" + sessionID + ":" + std::to_string(limit));
              const auto found = children.find(sessionID);
              if (found == children.end()) return ListResult{};
              return ListResult{found->second};
            },
        .interrupt =
            [this](const std::string &sessionID) {
              events.push_back("interrupt:" + sessionID);
              activeSessions.erase(sessionID);
            },
        .wait =
            [this](const std::string &sessionID) -> lazycode::Result<void, session_errors::NotFoundError> {
              events.push_back("wait:" + sessionID);
              return lazycode::Result<void, session_errors::NotFoundError>::ok();
            },
        .active =
            [this] {
              events.push_back("active");
              return activeSessions;
            },
    };
  }

  Jobs jobs() {
    return Jobs{.cancelSession =
                    [this](const std::string &sessionID, bool quiet) {
                      events.push_back(std::string("cancel:") + (quiet ? "quiet:" : "loud:") + sessionID);
                    }};
  }
};

}  // namespace

TEST_CASE("session stop tree cancels pending inbox, joins execution and recursively stops children",
          "[session-stop-tree]") {
  Harness harness;
  const std::string root = "ses_stop_root";
  const std::string child = "ses_stop_child";
  harness.activeSessions.insert(root);
  harness.inboxes[root] = {{.id = "msg_pending"}};
  harness.children[root] = {{.id = child}};

  const Interface stop = make(harness.sessions(), harness.jobs());
  stop.stopTree(root);

  CHECK(harness.cancelledInbox == std::vector<std::pair<std::string, std::string>>{{root, "msg_pending"}});
  CHECK_FALSE(codemode_agents::isStopping(root));
  CHECK_FALSE(codemode_agents::isStopping(child));
  const auto contains = [&](const std::vector<std::string> &events, const std::string &expected) {
    return std::find(events.begin(), events.end(), expected) != events.end();
  };
  CHECK(contains(harness.events, "cancel:quiet:" + root));
  CHECK(contains(harness.events, "interrupt:" + root));
  CHECK(contains(harness.events, "wait:" + root));
  CHECK(contains(harness.events, "cancel:quiet:" + child));
  CHECK(contains(harness.events, "interrupt:" + child));
  CHECK(contains(harness.events, "wait:" + child));
  // Both cancels happen around interrupt/wait for each session.
  const auto firstCancel = std::find(harness.events.begin(), harness.events.end(), "cancel:quiet:" + root);
  const auto interrupt = std::find(harness.events.begin(), harness.events.end(), "interrupt:" + root);
  const auto wait = std::find(harness.events.begin(), harness.events.end(), "wait:" + root);
  const auto secondCancel = std::find(wait, harness.events.end(), "cancel:quiet:" + root);
  CHECK(firstCancel < interrupt);
  CHECK(interrupt < wait);
  CHECK(secondCancel != harness.events.end());
}

TEST_CASE("session stop tree rechecks until newly appearing children, inbox and active work settle",
          "[session-stop-tree]") {
  Harness harness;
  const std::string root = "ses_stop_recheck";
  const std::string late = "ses_stop_late";
  harness.activeSessions.insert(root);
  int listCalls = 0;
  bool lateAdded = false;
  bool activeCleared = false;

  Sessions sessions = harness.sessions();
  sessions.list = [&](const std::string &sessionID, int limit) {
    harness.events.push_back("list:" + sessionID + ":" + std::to_string(limit));
    if (sessionID != root) return ListResult{};
    ++listCalls;
    // First pass sees no child; after root's second cancel, a late child
    // appears and must trigger another pass.
    if (listCalls == 1) return ListResult{};
    if (!lateAdded) {
      lateAdded = true;
      return ListResult{std::vector<ListedSession>{{.id = late}}};
    }
    return ListResult{std::vector<ListedSession>{{.id = late}}};
  };
  sessions.active = [&] {
    harness.events.push_back("active");
    if (!activeCleared && lateAdded) {
      activeCleared = true;
      harness.activeSessions.erase(root);
    }
    return harness.activeSessions;
  };

  const Interface stop = make(sessions, harness.jobs());
  stop.stopTree(root);

  CHECK(lateAdded);
  CHECK(activeCleared);
  CHECK_FALSE(codemode_agents::isStopping(root));
  CHECK_FALSE(codemode_agents::isStopping(late));
  const auto lateCancel = std::find(harness.events.begin(), harness.events.end(), "cancel:quiet:" + late);
  CHECK(lateCancel != harness.events.end());
}

TEST_CASE("session stop tree ignores inbox and wait errors and exposes cancelPendingInbox",
          "[session-stop-tree]") {
  Harness harness;
  const std::string root = "ses_stop_errors";
  harness.inboxes[root] = {{.id = "msg_one"}, {.id = "msg_two"}};
  harness.children[root] = {{.id = "ses_stop_errors_child"}};

  Sessions sessions = harness.sessions();
  sessions.inbox = [&](const std::string &sessionID) -> lazycode::Result<std::vector<InboxItem>, std::string> {
    harness.events.push_back("inbox-error:" + sessionID);
    return lazycode::Result<std::vector<InboxItem>, std::string>::err("db unavailable");
  };
  sessions.wait = [&](const std::string &sessionID) -> lazycode::Result<void, session_errors::NotFoundError> {
    harness.events.push_back("wait-notfound:" + sessionID);
    return lazycode::Result<void, session_errors::NotFoundError>::err(
        session_errors::NotFoundError{.sessionID = sessionID});
  };
  sessions.interrupt = [&](const std::string &sessionID) { harness.events.push_back("interrupt:" + sessionID); };
  sessions.active = [&] {
    return std::set<std::string>{};
  };

  const Interface stop = make(sessions, harness.jobs());
  stop.stopTree(root);
  CHECK(harness.cancelledInbox.empty());
  const auto contains = [&](const std::string &expected) {
    return std::find(harness.events.begin(), harness.events.end(), expected) != harness.events.end();
  };
  CHECK(contains("inbox-error:" + root));
  CHECK(contains("wait-notfound:" + root));
  CHECK(contains("interrupt:" + root));
  CHECK_FALSE(codemode_agents::isStopping(root));

  // Direct cancelPendingInbox still cancels every pending item and ignores a
  // failing cancelInbox callback.
  harness.inboxes[root] = {{.id = "msg_one"}, {.id = "msg_two"}};
  sessions.inbox = harness.sessions().inbox;
  sessions.cancelInbox = [&](const std::string &sessionID,
                            const std::string &inboxID) -> lazycode::Result<void, std::string> {
    harness.cancelledInbox.emplace_back(sessionID, inboxID);
    return lazycode::Result<void, std::string>::err("denied");
  };
  const Interface direct = make(sessions, harness.jobs());
  direct.cancelPendingInbox(root);
  CHECK(harness.cancelledInbox ==
        std::vector<std::pair<std::string, std::string>>{{root, "msg_one"}, {root, "msg_two"}});
}
