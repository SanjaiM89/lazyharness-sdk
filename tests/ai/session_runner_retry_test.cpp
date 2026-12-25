#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ai/model_retry.hpp"
#include "ai/session_runner_retry.hpp"

using namespace lazycode::ai;
using lazycode::Result;
namespace ai = lazycode::ai;
using ai::schema::AIError;
using ai::schema::AIErrorReason;
using ai::schema::HttpContext;
using ai::schema::Network;
using ai::schema::Provider;
using ai::schema::ProviderProblem;
using ai::schema::Timeout;
using ai::schema::TransportOperation;
using ai::schema::TransportType;

namespace {

const int64_t HOUR_MS = 60 * 60 * 1000;

AIError timeoutError() {
  Timeout reason;
  reason.message = "Timed out";
  reason.operation = TransportOperation::request;
  return AIError{AIErrorReason(reason), std::nullopt};
}

AIError internalError() {
  Provider reason;
  reason.problem = ProviderProblem::internal;
  reason.message = "internal";
  return AIError{AIErrorReason(reason), std::nullopt};
}

AIError networkError(const std::string &message, const std::optional<std::string> &code,
                     TransportOperation operation = TransportOperation::request) {
  Network reason;
  reason.message = message;
  reason.transport = TransportType::http;
  reason.operation = operation;
  reason.code = code;
  return AIError{AIErrorReason(reason), std::nullopt};
}

AIError dnsFailure() {
  Network reason;
  reason.message = "getaddrinfo ENOTFOUND opencode.ai";
  reason.transport = TransportType::http;
  reason.operation = TransportOperation::request;
  reason.code = "ENOTFOUND";
  reason.url = "https://opencode.ai/zen/v1/responses";
  return AIError{AIErrorReason(reason), std::nullopt};
}

AIError refused() { return networkError("Unable to connect", "ECONNREFUSED"); }

AIError certificate() {
  return networkError("DEPTH_ZERO_SELF_SIGNED_CERT: self signed certificate", "DEPTH_ZERO_SELF_SIGNED_CERT");
}

session_runner_retry::Input input(const AIError &cause) {
  session_runner_retry::Input value;
  value.cause = cause;
  value.error = ::lazycode::schema::session_error::Error{"provider.transport", cause.message(), std::nullopt,
                                                         std::nullopt, std::nullopt};
  value.agent = "build";
  value.model = ::lazycode::schema::model::Ref{"model", "provider", std::nullopt};
  value.hook = [](session_runner_retry::RetryEvent &) {};
  value.retry = cause.isRetryable();
  return value;
}

std::vector<bool> decisions(const AIError &cause, int count) {
  int64_t now = 0;
  auto policy = session_runner_retry::policy("ses_retry", model_retry::Policy([&] { return now; }));
  std::vector<bool> results;
  for (int index = 0; index < count; index++) results.push_back(policy.decide(input(cause)).retry);
  return results;
}

}  // namespace

TEST_CASE("stops retrying transport timeouts after three attempts", "[session-runner-retry]") {
  REQUIRE(decisions(timeoutError(), 4) == std::vector<bool>{true, true, true, false});
}

TEST_CASE("keeps the general allowance for other transient failures", "[session-runner-retry]") {
  std::vector<bool> expected(10, true);
  expected.push_back(false);
  REQUIRE(decisions(internalError(), 11) == expected);
}

TEST_CASE("keeps retrying an unreachable host for an hour with gaps of at most 30 seconds",
          "[session-runner-retry]") {
  int64_t now = 1'000'000;
  auto policy = session_runner_retry::policy("ses_retry", model_retry::Policy([&] { return now; }));
  const int64_t started = now;
  std::vector<int64_t> delays;
  const session_runner_retry::Input failure = input(dnsFailure());
  while (true) {
    const auto decision = policy.decide(failure);
    if (!decision.retry) break;
    delays.push_back(decision.delay);
    now += decision.delay;
  }
  const int64_t waited = now - started;
  REQUIRE(delays.size() > 100);
  REQUIRE(*std::max_element(delays.begin(), delays.end()) <= 30'000);
  REQUIRE(waited >= HOUR_MS);
  REQUIRE(waited <= HOUR_MS + 30'000);
}

TEST_CASE("keeps a refused connection on the general allowance", "[session-runner-retry]") {
  REQUIRE_FALSE(model_retry::isUnreachable(refused()));
  std::vector<bool> expected(10, true);
  expected.push_back(false);
  REQUIRE(decisions(refused(), 11) == expected);
}

TEST_CASE("doesn't retry a certificate failure even when the transport marks it retryable",
          "[session-runner-retry]") {
  const AIError failure = certificate();
  REQUIRE(failure.isRetryable());
  int64_t now = 0;
  auto policy = session_runner_retry::policy("ses_retry", model_retry::Policy([&] { return now; }));
  session_runner_retry::Input value = input(failure);
  value.retry = true;
  REQUIRE_FALSE(policy.decide(value).retry);
}

TEST_CASE("doesn't spend the general allowance on an unreachable host", "[session-runner-retry]") {
  int64_t now = 0;
  auto policy = session_runner_retry::policy("ses_retry", model_retry::Policy([&] { return now; }));
  const session_runner_retry::Input unreachable = input(dnsFailure());
  for (int index = 0; index < 20; index++) REQUIRE(policy.decide(unreachable).retry);
  std::vector<bool> results;
  const session_runner_retry::Input failure = input(internalError());
  for (int index = 0; index < 11; index++) results.push_back(policy.decide(failure).retry);
  std::vector<bool> expected(10, true);
  expected.push_back(false);
  REQUIRE(results == expected);
}

TEST_CASE("doesn't replay a call whose response was cut off by the network going down",
          "[session-runner-retry]") {
  int calls = 0;
  auto policy = model_retry::Policy([] { return int64_t{0}; });
  const AIError cutOff = networkError("Network is down", "ENETDOWN", TransportOperation::read);
  const auto result = model_retry::retryOneShot<int>(
      policy,
      [&]() -> Result<int, AIError> {
        calls++;
        return Result<int, AIError>::err(cutOff);
      },
      [](int64_t) { FAIL("should not sleep"); });
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(calls == 1);
}

TEST_CASE("doesn't replay a call cut off after a successful response that said to retry",
          "[session-runner-retry]") {
  int calls = 0;
  auto policy = model_retry::Policy([] { return int64_t{0}; });
  Network reason;
  reason.message = "Connection lost while reading the response: ECONNRESET";
  reason.transport = TransportType::http;
  reason.operation = TransportOperation::read;
  reason.code = "ECONNRESET";
  reason.http = HttpContext{"https://example.com", 200, {{"x-should-retry", "true"}}};
  const AIError cutOff{AIErrorReason(reason), std::nullopt};
  const auto result = model_retry::retryOneShot<int>(
      policy,
      [&]() -> Result<int, AIError> {
        calls++;
        return Result<int, AIError>::err(cutOff);
      },
      [](int64_t) { FAIL("should not sleep"); });
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(calls == 1);
}
