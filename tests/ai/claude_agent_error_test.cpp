#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "ai/claude_agent/error.hpp"
#include "schema/codec.hpp"

using namespace lazycode::ai::claude_agent;
using lazycode::schema::Json;

namespace {

Json rateLimitEvent(const std::string &status, const std::string &type, std::optional<int64_t> resetsAt) {
  Json info{{"status", status}, {"rateLimitType", type}};
  if (resetsAt) info["resetsAt"] = *resetsAt;
  return Json{{"type", "rate_limit_event"}, {"rate_limit_info", std::move(info)}};
}

Json assistantError(const std::string &error) {
  return Json{{"type", "assistant"}, {"parent_tool_use_id", nullptr}, {"error", error}};
}

Json resultSuccess(bool isError, const std::string &result, std::optional<int> status = std::nullopt) {
  Json message{{"type", "result"}, {"subtype", "success"}, {"is_error", isError}, {"result", result}};
  if (status) message["api_error_status"] = *status;
  return message;
}

error::Options fixedOptions(int64_t now, std::string formatted = "11/4/2026, 12:00:00 AM UTC") {
  error::Options options;
  options.now = [now]() { return now; };
  options.formatLocal = [formatted](int64_t) { return formatted; };
  return options;
}

}  // namespace

TEST_CASE("a successful result without errors or an HTTP failure produces no failure", "[claude-agent-error]") {
  auto driver = error::make(fixedOptions(1000));
  REQUIRE_FALSE(driver(Json{{"type", "assistant"}, {"parent_tool_use_id", nullptr}}).has_value());
  REQUIRE_FALSE(driver(Json{{"type", "rate_limit_event"},
                            {"rate_limit_info", Json{{"status", "allowed"}, {"overageStatus", "rejected"}}}})
                  .has_value());
  REQUIRE_FALSE(driver(resultSuccess(false, "COPPER-OTTER")).has_value());
  REQUIRE_FALSE(driver(Json{{"type", "result"}, {"subtype", "success"}, {"result", ""}}).has_value());
}

TEST_CASE("a failed result reports its text and rewrites the login hint", "[claude-agent-error]") {
  auto driver = error::make(fixedOptions(1000));
  const auto failed = driver(resultSuccess(true, "Please run /login to continue. Please run /login"));
  REQUIRE(failed.has_value());
  REQUIRE(failed->message == "Run `claude auth login` in a terminal to continue. Run `claude auth login` in a terminal");
  REQUIRE_FALSE(failed->limited);
  REQUIRE_FALSE(failed->retryAfterMs.has_value());
  REQUIRE_FALSE(failed->body.has_value());

  auto errors = error::make(fixedOptions(1000));
  const auto interrupted =
      errors(Json{{"type", "result"},
                  {"subtype", "error_during_execution"},
                  {"is_error", true},
                  {"errors", Json::array({"first line", "second line"})}});
  REQUIRE(interrupted.has_value());
  REQUIRE(interrupted->message == "first line\nsecond line");
  REQUIRE_FALSE(interrupted->limited);
}

TEST_CASE("a recorded API error result surfaces its provider message", "[claude-agent-error]") {
  auto driver = error::make(fixedOptions(1000));
  REQUIRE_FALSE(driver(assistantError("model_not_found")).has_value());
  const auto failed = driver(resultSuccess(
      true, "There's an issue with the selected model (claude-does-not-exist). It may not exist or you may not have access to it.", 404));
  REQUIRE(failed.has_value());
  REQUIRE(failed->message.find("claude-does-not-exist") != std::string::npos);
  REQUIRE_FALSE(failed->limited);
  // An empty result with a client HTTP status reports the status instead of answer text.
  const auto empty = driver(resultSuccess(true, "", 404));
  REQUIRE(empty.has_value());
  REQUIRE(empty->message == "Claude Code could not finish its reply (HTTP 404)");
}

TEST_CASE("a rejected usage window gives its reset date while allowed windows do not fail", "[claude-agent-error]") {
  const int64_t now = 1792800000000;
  auto driver = error::make(fixedOptions(now, "11/4/2026, 12:00:00 AM UTC"));
  REQUIRE_FALSE(driver(rateLimitEvent("rejected", "seven_day_sonnet", 1792800000)).has_value());
  REQUIRE_FALSE(driver(assistantError("rate_limit")).has_value());
  const auto failed = driver(resultSuccess(true, "Weekly limit reached."));
  REQUIRE(failed.has_value());
  REQUIRE(failed->message == "Weekly limit reached. Resets at 11/4/2026, 12:00:00 AM UTC.");
  REQUIRE(failed->limited);
  REQUIRE(failed->retryAfterMs == std::optional<int64_t>(0));
  REQUIRE(failed->body.has_value());
  REQUIRE(Json::parse(*failed->body).at("rateLimitType") == std::string("seven_day_sonnet"));

  for (const char *status : {"allowed", "allowed_warning", "rejected"}) {
    auto successful = error::make(fixedOptions(now));
    successful(rateLimitEvent(status, "seven_day_sonnet", 1792800000));
    REQUIRE_FALSE(successful(resultSuccess(false, "COPPER-OTTER")).has_value());
  }

  // A later allowed event clears the rejected window while the assistant error code persists.
  auto recovered = error::make(fixedOptions(now));
  recovered(rateLimitEvent("rejected", "seven_day_sonnet", 1792800000));
  recovered(rateLimitEvent("allowed", "seven_day_sonnet", 1792800000));
  recovered(assistantError("rate_limit"));
  const auto later = recovered(resultSuccess(true, "Weekly limit reached.", 429));
  REQUIRE(later.has_value());
  REQUIRE(later->message == "Weekly limit reached.");
  REQUIRE(later->limited);
  REQUIRE_FALSE(later->retryAfterMs.has_value());
  REQUIRE_FALSE(later->body.has_value());

  // Without a rejected window or Claude's own limit error, a 429 is not known to be the plan limit.
  auto unknown = error::make(fixedOptions(now));
  const auto plain = unknown(resultSuccess(true, "HTTP 429", 429));
  REQUIRE(plain.has_value());
  REQUIRE_FALSE(plain->limited);
}

TEST_CASE("a spent plan reports its window, reset text and wait", "[claude-agent-error]") {
  const int64_t nowSeconds = 1792796400;
  auto driver = error::make(fixedOptions(nowSeconds * 1000, "11/4/2026, 12:00:00 AM UTC"));
  driver(rateLimitEvent("rejected", "five_hour", nowSeconds + 3600));
  const auto spent = driver(resultSuccess(true, "", 429));
  REQUIRE(spent.has_value());
  REQUIRE(spent->message == "Claude Code subscription limit reached (five hour). Resets at 11/4/2026, 12:00:00 AM UTC.");
  REQUIRE(spent->limited);
  REQUIRE(spent->retryAfterMs == std::optional<int64_t>(3600 * 1000));
  REQUIRE(spent->body.has_value());
  REQUIRE(Json::parse(*spent->body) ==
          Json{{"status", "rejected"}, {"rateLimitType", "five_hour"}, {"resetsAt", nowSeconds + 3600}});

  // A window that has already reset leaves nothing to wait for.
  auto past = error::make(fixedOptions(nowSeconds * 1000, "11/4/2026, 12:00:00 AM UTC"));
  past(rateLimitEvent("rejected", "five_hour", nowSeconds - 3600));
  past(assistantError("rate_limit"));
  const auto expired = past(resultSuccess(true, "Weekly limit reached."));
  REQUIRE(expired.has_value());
  REQUIRE(expired->retryAfterMs == std::optional<int64_t>(0));
  REQUIRE(expired->message.starts_with("Weekly limit reached. Resets at "));

  // Claude Code names the limit without reporting its window, so there is no reset to carry.
  auto noWindow = error::make(fixedOptions(nowSeconds * 1000));
  noWindow(assistantError("rate_limit"));
  const auto unknown = noWindow(resultSuccess(true, "Weekly limit reached."));
  REQUIRE(unknown.has_value());
  REQUIRE(unknown->message == "Weekly limit reached.");
  REQUIRE(unknown->limited);
  REQUIRE_FALSE(unknown->retryAfterMs.has_value());
  REQUIRE_FALSE(unknown->body.has_value());
}

TEST_CASE("empty successes after API retries report the terminal HTTP status", "[claude-agent-error]") {
  for (const int status : {500, 529}) {
    auto driver = error::make(fixedOptions(1000));
    const auto failed = driver(resultSuccess(false, "", status));
    REQUIRE(failed.has_value());
    const std::string expectedPrefix =
        status == 529 ? "Anthropic is overloaded (529)." : "Anthropic returned HTTP " + std::to_string(status) + ".";
    REQUIRE(failed->message == expectedPrefix + " Claude Code exhausted its retries. Try again shortly.");
    REQUIRE_FALSE(failed->limited);
  }
  auto driver = error::make(fixedOptions(1000));
  REQUIRE_FALSE(driver(Json{{"type", "result"},
                            {"subtype", "success"},
                            {"is_error", false},
                            {"result", ""},
                            {"api_error_status", nullptr}})
                  .has_value());
  // A status below 400 with empty result text falls back to the generic message.
  const auto zero = driver(resultSuccess(true, "", 0));
  REQUIRE(zero.has_value());
  REQUIRE(zero->message == "Claude Code could not finish its reply");
  const auto clientError = driver(resultSuccess(true, "", 400));
  REQUIRE(clientError.has_value());
  REQUIRE(clientError->message == "Claude Code could not finish its reply (HTTP 400)");
}
