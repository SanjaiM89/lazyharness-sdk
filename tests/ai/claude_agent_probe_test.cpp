#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>

#include <optional>
#include <string>

#include "ai/claude_agent/claude/probe.hpp"
#include "schema/codec.hpp"

using namespace lazycode::ai::claude_agent::claude;
using lazycode::schema::Json;

TEST_CASE("only 2.1.248 or later is compatible", "[claude-agent-probe]") {
  REQUIRE_FALSE(probe::versionError("2.1.248").has_value());
  const auto old = probe::versionError("2.1.247");
  REQUIRE(old.has_value());
  REQUIRE(old->find("claude update") != std::string::npos);
  REQUIRE(old->find("2.1.247 is too old; 2.1.248 or later is required.") != std::string::npos);
  const auto missing = probe::versionError(std::nullopt);
  REQUIRE(missing.has_value());
  REQUIRE(missing->find("claude update") != std::string::npos);
}

TEST_CASE("only a missing credential counts as logged out", "[claude-agent-probe]") {
  probe::AccountInfo none;
  none.tokenSource = "none";
  none.apiProvider = "firstParty";
  REQUIRE_FALSE(probe::isLoggedIn(none));

  probe::AccountInfo key;
  key.tokenSource = "none";
  key.apiKeySource = "ANTHROPIC_API_KEY";
  REQUIRE(probe::isLoggedIn(key));

  probe::AccountInfo subscription;
  subscription.subscriptionType = "Claude Team";
  subscription.apiProvider = "firstParty";
  REQUIRE(probe::isLoggedIn(subscription));
}

TEST_CASE("version comparison ignores pre-release and build suffixes", "[claude-agent-probe]") {
  REQUIRE(probe::atLeast("2.1.248", "2.1.248"));
  REQUIRE(probe::atLeast("2.1.248-beta.1", "2.1.248"));
  REQUIRE(probe::atLeast("2.1.248+build.7", "2.1.248"));
  REQUIRE(probe::atLeast("2.1.249", "2.1.248"));
  REQUIRE(probe::atLeast("2.2.0", "2.1.248"));
  REQUIRE(probe::atLeast("3.0", "2.1.248"));
  REQUIRE(probe::atLeast("2.1.248", "2.1"));
  REQUIRE_FALSE(probe::atLeast("2.1.247", "2.1.248"));
  REQUIRE_FALSE(probe::atLeast("2.1", "2.1.248"));
  REQUIRE_FALSE(probe::atLeast("1.99.999", "2.1.248"));

  REQUIRE(probe::supportsContext("2.1.257"));
  REQUIRE(probe::supportsContext("2.1.257-rc.1"));
  REQUIRE_FALSE(probe::supportsContext("2.1.256"));
  REQUIRE_FALSE(probe::supportsContext(std::nullopt));
}

TEST_CASE("context window must be a positive safe integer", "[claude-agent-probe]") {
  REQUIRE(probe::contextWindow(Json{{"rawMaxTokens", 1000000}}) == 1000000);
  REQUIRE(probe::contextWindow(Json{{"rawMaxTokens", 9007199254740991LL}}) == 9007199254740991LL);
  for (const auto &invalid : {Json{{"rawMaxTokens", 0}}, Json{{"rawMaxTokens", -1}},
                              Json{{"rawMaxTokens", 1.5}}, Json{{"rawMaxTokens", 9007199254740992.0}},
                              Json{{"rawMaxTokens", "1000"}}, Json{{"other", 200000}}, Json::array()}) {
    REQUIRE_THROWS_WITH(probe::contextWindow(invalid), "Claude Code did not report a valid context window");
  }
}

TEST_CASE("login message names the config directory when present", "[claude-agent-probe]") {
  REQUIRE(probe::loginMessage(std::nullopt) ==
          "Claude Code is not logged in. Run `claude auth login` in a terminal.");
  REQUIRE(probe::loginMessage(std::string("/home/me/.claude-work")) ==
          "Claude Code is not logged in. Run `CLAUDE_CONFIG_DIR=\"/home/me/.claude-work\" claude auth login` in a "
          "terminal.");
  REQUIRE(probe::loginMessage(std::string("C:\\Users\\me\\.claude-work"), true) ==
          "Claude Code is not logged in. Run `$env:CLAUDE_CONFIG_DIR = \"C:\\Users\\me\\.claude-work\"; claude auth "
          "login` in PowerShell.");
  probe::AccountInfo account;
  REQUIRE(probe::isLoggedIn(account));
  account.tokenSource = "none";
  REQUIRE_FALSE(probe::isLoggedIn(account));
}
