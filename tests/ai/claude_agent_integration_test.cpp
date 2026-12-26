#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>

#include "ai/claude_agent/integration.hpp"

using namespace lazycode::ai::claude_agent;
using namespace lazycode::ai::claude_agent::integration;

TEST_CASE("Claude Agent integration metadata", "[claude-agent-integration]") {
  CHECK(METHOD_ID == "claude-login");
  CHECK(integrationName == "Claude Agent");
  CHECK(providerID == "claude-agent");
  CHECK(methodLabel == "Claude Agent");

  const auto descriptor = method();
  CHECK(descriptor.id == "claude-login");
  CHECK(descriptor.label == "Claude Agent");
  CHECK_FALSE(descriptor.form.has_value());
}

TEST_CASE("Claude Agent integration maps status states to connection problems", "[claude-agent-integration]") {
  using Status = lazycode::schema::connection::Status;

  CHECK_FALSE(problem(Checking{}).has_value());

  const auto missing = problem(Missing{});
  REQUIRE(missing.has_value());
  CHECK(*missing == Status{.status = "needs_auth",
                           .message = "Claude Code is not installed. Install it, then run `claude auth login`.",
                           .url = "https://code.claude.com/docs/en/setup"});

  const auto failed = problem(Failed{.message = "Claude Code exited with code 1"});
  REQUIRE(failed.has_value());
  CHECK(*failed == Status{.status = "needs_auth", .message = "Claude Code exited with code 1"});
  CHECK_FALSE(failed->url.has_value());

  {
    claude::probe::AccountInfo account{.tokenSource = std::string("oauth")};
    const auto result = problem(Ready{.account = account, .configDir = std::string("/tmp/claude")});
    CHECK_FALSE(result.has_value());
  }
  {
    claude::probe::AccountInfo account{.tokenSource = std::string("none"),
                               .apiKeySource = std::string("ANTHROPIC_API_KEY")};
    CHECK_FALSE(problem(Ready{.account = account, .configDir = std::nullopt}).has_value());
  }
  {
    claude::probe::AccountInfo account{.tokenSource = std::string("none")};
    const auto loggedOut = problem(Ready{.account = account, .configDir = std::nullopt});
    REQUIRE(loggedOut.has_value());
    CHECK(*loggedOut ==
          Status{.status = "needs_auth",
                 .message = "Claude Code is not logged in. Run `claude auth login` in a terminal."});

    const auto withDir = problem(Ready{.account = account, .configDir = std::string("/tmp/claude")});
    REQUIRE(withDir.has_value());
    CHECK(withDir->message ==
          "Claude Code is not logged in. Run `CLAUDE_CONFIG_DIR=\"/tmp/claude\" claude auth login` in a terminal.");

    const auto windows = problem(Ready{.account = account, .configDir = std::string("/tmp/claude")}, true);
    REQUIRE(windows.has_value());
    CHECK(windows->message ==
          "Claude Code is not logged in. Run `$env:CLAUDE_CONFIG_DIR = \"/tmp/claude\"; claude auth login` in "
          "PowerShell.");
  }
}
