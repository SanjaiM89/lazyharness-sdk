#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/automation_author.hpp"
#include "schema/session_affinity.hpp"
#include "schema/subagent_depth.hpp"

using namespace lazycode::schema;

namespace {

session::Info makeSession(std::string id, std::optional<std::string> parent = std::nullopt,
                          std::optional<session::Fork> fork = std::nullopt) {
  session::Info info;
  info.id = std::move(id);
  info.parentID = std::move(parent);
  info.fork = std::move(fork);
  info.projectID = "global";
  info.location = location::Ref{.directory = "/tmp"};
  return info;
}

config::Entry experimentalDoc(std::optional<config::experimental::Info> experimental) {
  config::Info info;
  info.experimental = experimental;
  return config::Document{.info = info};
}

}  // namespace

TEST_CASE("session affinity uses parent, fork source, then own id") {
  session::Fork fork{.sessionID = "ses_fork", .boundary = session_fork::Before{.messageID = "msg_1"}};
  CHECK(session_affinity::get(makeSession("ses_child", "ses_parent", fork)) == "ses_parent");
  CHECK(session_affinity::get(makeSession("ses_forked", std::nullopt, fork)) == "ses_fork");
  CHECK(session_affinity::get(makeSession("ses_own")) == "ses_own");
}

TEST_CASE("automation author matches the issuing session and agent") {
  session::Info owner = makeSession("ses_a");
  owner.agent = "build";
  agent::Info build = agent::defaultInfo("build");
  agent::Info plan = agent::defaultInfo("plan");
  const auto invocation = automation_author::invocation("ses_a", "build", "msg_1", "call_1");

  CHECK(invocation.source.messageID == "msg_1");
  CHECK(invocation.source.id == "call_1");
  CHECK(automation_author::matchesAuthor(owner, &build, invocation));
  // Switched agents do not author calls issued by the previous agent.
  CHECK_FALSE(automation_author::matchesAuthor(owner, &plan, invocation));
  CHECK_FALSE(automation_author::matchesAuthor(owner, nullptr, invocation));
  const session::Info other = makeSession("ses_b");
  CHECK_FALSE(automation_author::matchesAuthor(other, &build, invocation));
}

TEST_CASE("subagent depth reaches the configured generation limit") {
  const auto lookup = [](const std::map<std::string, session::Info> &sessions) {
    return [&sessions](const session::ID &id) -> std::optional<session::Info> {
      const auto found = sessions.find(id);
      if (found == sessions.end()) return std::nullopt;
      return found->second;
    };
  };

  const std::map<std::string, session::Info> sessions{
      {"ses_root", makeSession("ses_root")},
      {"ses_child", makeSession("ses_child", "ses_root")},
      {"ses_grandchild", makeSession("ses_grandchild", "ses_child")},
  };
  const session::Info root = sessions.at("ses_root");
  const session::Info child = sessions.at("ses_child");
  const session::Info grandchild = sessions.at("ses_grandchild");

  // Default limit is 2.
  CHECK_FALSE(subagent_depth::reached(root, lookup(sessions), {}).has_value());
  CHECK_FALSE(subagent_depth::reached(child, lookup(sessions), {}).has_value());
  CHECK(subagent_depth::reached(grandchild, lookup(sessions), {}) == 2);

  // A configured limit of 1 rejects the second generation below it.
  config::experimental::Info depth;
  depth.subagent_depth = 1;
  const std::vector<config::Entry> limited{experimentalDoc(depth)};
  CHECK_FALSE(subagent_depth::reached(root, lookup(sessions), limited).has_value());
  CHECK(subagent_depth::reached(child, lookup(sessions), limited) == 1);

  // Latest config entry wins; a later document without subagent_depth falls
  // back to the default rather than the earlier value.
  config::experimental::Info deeper;
  deeper.subagent_depth = 3;
  const std::vector<config::Entry> overridden{
      experimentalDoc(deeper),
      config::Directory{.path = "/ignored"},
      experimentalDoc(config::experimental::Info{}),
  };
  CHECK(subagent_depth::reached(grandchild, lookup(sessions), overridden) == 2);
  const std::vector<config::Entry> deep{experimentalDoc(deeper)};
  // Chain is shorter than 3, so a missing parent ends the check before the limit.
  CHECK_FALSE(subagent_depth::reached(grandchild, lookup(sessions), deep).has_value());

  // A missing parent session stops the walk.
  const session::Info orphan = makeSession("ses_orphan", "ses_missing");
  CHECK_FALSE(subagent_depth::reached(orphan, lookup(sessions), {}).has_value());
  // A limit of 0 is reached immediately.
  config::experimental::Info zero;
  zero.subagent_depth = 0;
  CHECK(subagent_depth::reached(root, lookup(sessions), {experimentalDoc(zero)}) == 0);
}
