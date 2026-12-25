#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "ai/claude_agent/stream.hpp"
#include "schema/codec.hpp"

using namespace lazycode::ai::claude_agent;
using lazycode::schema::Json;
namespace ai_schema = lazycode::ai::schema;

namespace {

std::vector<Json> loadMessages(const std::string &name) {
  std::ifstream input(std::string(TEST_DATA_DIR) + "/claude_agent/recordings/" + name + ".jsonl");
  REQUIRE(input.good());
  std::string line;
  REQUIRE(std::getline(input, line));  // header
  std::vector<Json> messages;
  while (std::getline(input, line)) {
    if (line.empty()) continue;
    const Json entry = Json::parse(line);
    if (entry.value("from", "") != "claude") continue;
    if (!entry.contains("message")) continue;
    messages.push_back(entry.at("message"));
  }
  return messages;
}

Json recordedResult(const std::string &name, size_t index = 0) {
  size_t found = 0;
  for (const auto &message : loadMessages(name)) {
    if (message.value("type", "") != "result") continue;
    if (found == index) return message;
    ++found;
  }
  FAIL("No result " << index << " in " << name);
  return Json();
}

Json recordedAssistantError() {
  for (const auto &message : loadMessages("api-error")) {
    if (message.value("type", "") == "assistant" && message.contains("error") && !message.at("error").is_null() &&
        message.at("error").is_string() && !message.at("error").get<std::string>().empty())
      return message;
  }
  FAIL("No recorded assistant error");
  return Json();
}

Json assistantRateLimit() { return Json{{"type", "assistant"}, {"parent_tool_use_id", nullptr}, {"error", "rate_limit"}}; }

Json rateLimitEvent(const std::string &status, const std::string &type, std::optional<int64_t> resetsAt) {
  Json info{{"status", status}, {"rateLimitType", type}};
  if (resetsAt) info["resetsAt"] = *resetsAt;
  return Json{{"type", "rate_limit_event"}, {"rate_limit_info", std::move(info)}};
}

error::Options fixedOptions(int64_t now, std::string formatted = "11/4/2026, 12:00:00 AM UTC") {
  error::Options options;
  options.now = [now]() { return now; };
  options.formatLocal = [formatted](int64_t) { return formatted; };
  return options;
}

const stream::Error &onlyError(const std::vector<stream::Part> &parts) {
  REQUIRE(parts.size() == 1);
  REQUIRE(stream::type(parts.front()) == "error");
  return std::get<stream::Error>(parts.front());
}

const ai_schema::AIError &quotaError(const std::vector<stream::Part> &parts) {
  const auto &part = onlyError(parts);
  const auto *typed = std::get_if<ai_schema::AIError>(&part.error);
  REQUIRE(typed != nullptr);
  REQUIRE(std::holds_alternative<ai_schema::QuotaExceeded>(typed->reason));
  return *typed;
}

Json withResult(const Json &base, const std::string &result, bool isError, std::optional<int> status,
                bool setStatus = true) {
  Json message = base;
  message["subtype"] = "success";
  message["is_error"] = isError;
  message["result"] = result;
  if (setStatus) {
    if (status) message["api_error_status"] = *status;
    else message["api_error_status"] = nullptr;
  }
  return message;
}

}  // namespace

TEST_CASE("a recorded failed turn ends in an error after its text, without a finish", "[claude-agent-stream]") {
  auto convert = stream::make();
  std::vector<stream::Part> parts;
  for (const auto &message : loadMessages("text-cancel")) {
    if (message.value("type", "") == "control_response") continue;
    for (auto &part : convert(message)) parts.push_back(std::move(part));
    if (message.value("type", "") == "result") break;
  }
  bool sawTextDelta = false;
  bool sawFinish = false;
  for (const auto &part : parts) {
    if (stream::type(part) == "text-delta") sawTextDelta = true;
    if (stream::type(part) == "finish") sawFinish = true;
  }
  REQUIRE(sawTextDelta);
  REQUIRE_FALSE(parts.empty());
  REQUIRE(stream::type(parts.back()) == "error");
  REQUIRE_FALSE(sawFinish);
}

TEST_CASE("a recorded API error is an error, not answer text", "[claude-agent-stream]") {
  auto convert = stream::make();
  REQUIRE(convert(recordedAssistantError()).empty());
  const auto parts = convert(recordedResult("api-error"));
  const auto &part = onlyError(parts);
  REQUIRE(stream::message(part).find("claude-does-not-exist") != std::string::npos);
}

TEST_CASE("a rejected weekly window gives its reset date, while allowed windows do not fail",
          "[claude-agent-stream]") {
  const int64_t resetsAt = 1792800000;
  const auto options = fixedOptions(resetsAt * 1000);
  auto convert = stream::make({}, options);
  REQUIRE(convert(rateLimitEvent("rejected", "seven_day_sonnet", resetsAt)).empty());
  REQUIRE(convert(assistantRateLimit()).empty());
  const auto failed = convert(withResult(recordedResult("text"), "Weekly limit reached.", true, std::nullopt));
  const auto &part = onlyError(failed);
  REQUIRE(stream::message(part).find("12:00:00 AM") != std::string::npos);

  for (const char *status : {"allowed", "allowed_warning", "rejected"}) {
    auto successful = stream::make({}, options);
    Json info = rateLimitEvent(status, "seven_day_sonnet", resetsAt);
    info["rate_limit_info"]["overageStatus"] = "allowed";
    REQUIRE(successful(info).empty());
    const auto result = successful(withResult(recordedResult("text"), "COPPER-OTTER", false, std::nullopt));
    REQUIRE_FALSE(result.empty());
    REQUIRE(stream::type(result.back()) == "finish");
  }

  // A later allowed event clears the rejected window.
  auto recovered = stream::make({}, options);
  recovered(rateLimitEvent("rejected", "seven_day_sonnet", resetsAt));
  Json allowed = rateLimitEvent("allowed", "seven_day_sonnet", resetsAt);
  allowed["rate_limit_info"]["overageStatus"] = "rejected";
  recovered(allowed);
  Json failed429 = withResult(recordedResult("text"), "Weekly limit reached.", true, std::nullopt);
  failed429["api_error_status"] = 429;
  const auto later = recovered(failed429);
  const auto &laterPart = onlyError(later);
  REQUIRE(stream::message(laterPart).find("Resets at") == std::string::npos);
  // Without a rejected window or Claude's own limit error, a 429 is not known
  // to be the plan's limit.
  REQUIRE(std::holds_alternative<error::Failure>(laterPart.error));
}

TEST_CASE("a spent plan is a quota error that carries the wait until its window resets", "[claude-agent-stream]") {
  const int64_t now = 1792796400;
  const int64_t hour = 3600;
  const auto options = fixedOptions(now * 1000);

  const auto spent = [&](std::optional<int64_t> resetsAt, bool assistantError, const std::string &result) {
    auto convert = stream::make({}, options);
    if (resetsAt) convert(rateLimitEvent("rejected", "five_hour", resetsAt));
    if (assistantError) convert(assistantRateLimit());
    const auto parts = convert(withResult(recordedResult("text"), result, true, assistantError ? std::nullopt : std::optional<int>(429)));
    const auto &errorPart = onlyError(parts);
    const auto &typed = quotaError(parts);
    return std::pair<stream::Error, ai_schema::AIError>{errorPart, typed};
  };

  const int64_t resetsAt = now + hour;
  const auto waiting = spent(resetsAt, false, "");
  const auto &quota = std::get<ai_schema::QuotaExceeded>(waiting.second.reason);
  REQUIRE(quota.message.starts_with("Claude Code subscription limit reached (five hour). Resets at "));
  REQUIRE(quota.retryAfterMs.has_value());
  REQUIRE(*quota.retryAfterMs > static_cast<uint32_t>((hour - 60) * 1000));
  REQUIRE(*quota.retryAfterMs <= static_cast<uint32_t>(hour * 1000));
  REQUIRE(quota.body.has_value());
  REQUIRE(Json::parse(*quota.body) ==
          Json{{"status", "rejected"}, {"rateLimitType", "five_hour"}, {"resetsAt", resetsAt}});

  // A window that has already reset leaves nothing to wait for.
  const auto expired = spent(now - hour, true, "Weekly limit reached.");
  REQUIRE(std::get<ai_schema::QuotaExceeded>(expired.second.reason).retryAfterMs == std::optional<uint32_t>(0));

  // Claude Code names the limit without reporting its window, so there is no
  // reset to carry.
  const auto unknown = spent(std::nullopt, true, "Weekly limit reached.");
  const auto &unknownQuota = std::get<ai_schema::QuotaExceeded>(unknown.second.reason);
  REQUIRE(unknownQuota.message == "Weekly limit reached.");
  REQUIRE_FALSE(unknownQuota.retryAfterMs.has_value());
  REQUIRE_FALSE(unknownQuota.body.has_value());
}

TEST_CASE("empty successes after API retries report the terminal HTTP status", "[claude-agent-stream]") {
  for (const int status : {500, 529}) {
    auto convert = stream::make();
    const auto parts = convert(withResult(recordedResult("text"), "", false, status));
    const auto &part = onlyError(parts);
    const std::string text = stream::message(part);
    REQUIRE(text.find(std::to_string(status)) != std::string::npos);
    REQUIRE(text.find("retries") != std::string::npos);
    REQUIRE_FALSE(std::any_of(parts.begin(), parts.end(), [](const auto &p) { return stream::type(p) == "finish"; }));
  }
  auto convert = stream::make();
  const auto parts = convert(withResult(recordedResult("text"), "", false, std::nullopt));
  REQUIRE_FALSE(parts.empty());
  REQUIRE(stream::type(parts.back()) == "finish");
}
