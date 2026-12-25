#include <catch2/catch_test_macros.hpp>

#include <string>

#include "schema/plugin_fork_notice.hpp"

using namespace lazycode::schema;

TEST_CASE("builds the synthetic fork notice for a forked session") {
  const auto message = plugin_fork_notice::synthetic("ses_123");
  CHECK(message.sessionID == "ses_123");
  CHECK(message.id == "msg_fork_notice_ses_123");
  CHECK(message.description == "Fork notice");
  CHECK_FALSE(message.resume);
  CHECK(message.text == plugin_fork_notice::notice());
}

TEST_CASE("matches the upstream fork notice text") {
  const std::string expected =
      "<fork-notice>\n"
      "This conversation is a fork of another conversation, copied up to the previous message. The original "
      "conversation keeps going on its own and may be active right now, as may other forks of it.\n"
      "- Work started before the fork belongs to the original: background subagents, background shells, schedules, "
      "and follow-ups promised there. Their results and notifications go to the original, never here, and you can't "
      "continue those subagents. Don't wait for them, redo them, or report their results as yours; if it matters, "
      "check what already happened (files, git, PRs, CI).\n"
      "- Files, repositories, branches and external services are shared with the original. Before changing something "
      "the original was working on (its uncommitted changes, branches, worktrees, PRs, deploys, messages), check its "
      "current state, and put work that diverges from it on a new branch or worktree.\n"
      "- Otherwise work normally: new tasks need no extra checks, branches or questions.\n"
      "- If it's unclear whether this fork or the original should do something, ask.\n"
      "</fork-notice>";
  CHECK(plugin_fork_notice::notice() == expected);
  CHECK(plugin_fork_notice::synthetic("ses_other").text == expected);
  CHECK(plugin_fork_notice::synthetic("ses_other").id == "msg_fork_notice_ses_other");
}
