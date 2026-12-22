#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "schema/go_refusal.hpp"

using namespace lazycode::schema::go_refusal;

namespace {

std::string body(const nlohmann::json &metadata) {
  const nlohmann::json envelope = {{"error", {{"type", "permission_error"}, {"message", "\xE2\x80\xA6"}}},
                                   {"metadata", metadata}};
  return envelope.dump();
}

}  // namespace

TEST_CASE("reads the standing, when Go resumes and the action OpenCode Console offers", "[go-refusal]") {
  const auto info = decode(body({{"workspace", "wrk_go"},
                                 {"reason", "paused"},
                                 {"resumesAt", "2027-01-10T00:00:00.000Z"},
                                 {"action", {{"kind", "resume"}, {"url", "https://opencode.ai/console/wrk_go/go"}}}}));
  REQUIRE(info.has_value());
  REQUIRE(info->workspace == std::optional<std::string>("wrk_go"));
  REQUIRE(info->reason == std::optional<Reason>(Reason::paused));
  REQUIRE(info->resumesAt == parseDate("2027-01-10T00:00:00.000Z"));
  REQUIRE(info->action == std::optional<Action>(Action{ActionKind::resume, "https://opencode.ai/console/wrk_go/go"}));
  REQUIRE_FALSE(info->secondary.has_value());
}

TEST_CASE("reads a usage limit's window, plan and both actions", "[go-refusal]") {
  const auto info = decode(body({{"workspace", "wrk_go"},
                                 {"limitName", "5 hour"},
                                 {"product", "go"},
                                 {"action", {{"kind", "extra_usage"}, {"url", "https://opencode.ai/console/wrk_go/go"}}},
                                 {"secondary",
                                  {{"kind", "upgrade"}, {"url", "https://opencode.ai/console/wrk_go/go?upgrade=1"}}}}));
  REQUIRE(info.has_value());
  REQUIRE(info->limitName == std::optional<std::string>("5 hour"));
  REQUIRE(info->product == std::optional<std::string>("go"));
  REQUIRE(info->action->kind == ActionKind::extra_usage);
  REQUIRE(info->secondary ==
          std::optional<Action>(Action{ActionKind::upgrade, "https://opencode.ai/console/wrk_go/go?upgrade=1"}));
}

TEST_CASE("reads an empty balance's source and its add balance action", "[go-refusal]") {
  const auto info = decode(body(
      {{"workspace", "wrk_go"},
       {"source", "go_balance"},
       {"action", {{"kind", "add_balance"}, {"url", "https://opencode.ai/console/wrk_go/billing?credits=1"}}}}));
  REQUIRE(info.has_value());
  REQUIRE(info->source == std::optional<FundingSource>(FundingSource::go_balance));
  REQUIRE(info->action ==
          std::optional<Action>(Action{ActionKind::add_balance, "https://opencode.ai/console/wrk_go/billing?credits=1"}));
}

TEST_CASE("drops an unknown or malformed field and keeps the rest", "[go-refusal]") {
  const auto info = decode(body(
      {{"workspace", "wrk_go"}, {"reason", "later"}, {"resumesAt", "soon"}, {"action", {{"kind", "teleport"}, {"url", "x"}}}}));
  REQUIRE(info.has_value());
  REQUIRE(info->workspace == std::optional<std::string>("wrk_go"));
  REQUIRE_FALSE(info->reason.has_value());
  REQUIRE_FALSE(info->resumesAt.has_value());
  REQUIRE_FALSE(info->action.has_value());
  REQUIRE_FALSE(info->secondary.has_value());
}

TEST_CASE("offers only actions that open OpenCode Console over HTTPS", "[go-refusal]") {
  const auto action = [](const std::string &url) -> std::optional<std::string> {
    const auto info = decode(body({{"reason", "ended"}, {"action", {{"kind", "renew"}, {"url", url}}}}));
    if (!info || !info->action) return std::nullopt;
    return info->action->url;
  };
  REQUIRE(action("https://opencode.ai/console/wrk_go/go?comeback=1") ==
          std::optional<std::string>("https://opencode.ai/console/wrk_go/go?comeback=1"));
  REQUIRE(action("https://dev.opencode.ai/console/wrk_go/go") ==
          std::optional<std::string>("https://dev.opencode.ai/console/wrk_go/go"));
  REQUIRE_FALSE(action("https://opencode.ai.example.com/go").has_value());
  REQUIRE_FALSE(action("https://user:pass@opencode.ai/console/wrk_go/go").has_value());
  REQUIRE_FALSE(action("http://opencode.ai/console/wrk_go/go").has_value());
  REQUIRE_FALSE(action("javascript:alert(1)").has_value());
}

TEST_CASE("ignores bodies without metadata and workspace IDs that aren't one", "[go-refusal]") {
  REQUIRE_FALSE(decode(std::nullopt).has_value());
  REQUIRE_FALSE(decode("not json").has_value());
  REQUIRE_FALSE(decode(nlohmann::json({{"error", {{"message", "nope"}}}}).dump()).has_value());
  const auto info = decode(body({{"workspace", "../../evil"}}));
  REQUIRE(info.has_value());
  REQUIRE_FALSE(info->workspace.has_value());
}

TEST_CASE("GoRefusal.goPage links the workspace's Go page, or Console's own", "[go-refusal]") {
  REQUIRE(goPage("wrk_go") == "https://opencode.ai/console/wrk_go/go");
  REQUIRE(goPage(std::nullopt) == "https://opencode.ai/console/go");
}
