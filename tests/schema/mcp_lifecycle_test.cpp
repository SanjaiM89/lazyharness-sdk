#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/mcp_lifecycle.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::mcp_lifecycle;

namespace {

Retained retainedData(const std::string &toolName, const std::string &instruction = "use it") {
  Retained out;
  out.tools.push_back(mcp_resilience::SavedTool{.name = toolName, .inputSchema = Json::object()});
  out.instructions = instruction;
  out.skills = {Json{{"name", toolName + "-skill"}}};
  return out;
}

Starting startingPhase(double started, const Latch &latch, std::optional<Retained> retained = std::nullopt,
                       std::optional<mcp_resilience::Retry> retry = std::nullopt) {
  Starting out;
  out.started = started;
  out.settled = latch;
  out.retained = std::move(retained);
  out.retry = std::move(retry);
  return out;
}

}  // namespace

TEST_CASE("MCP lifecycle Connecting starts a new attempt only when not already starting", "[mcp-lifecycle]") {
  const Latch first;
  const Latch second;
  const Retained retained = retainedData("echo");
  const mcp_resilience::Retry retrySchedule{.failures = 2, .retryAt = 5'000};

  const Phase fromDisabled = Disabled{};
  const Phase startedFromDisabled = next(fromDisabled, Connecting{.started = 10, .settled = first});
  REQUIRE(std::holds_alternative<Starting>(startedFromDisabled));
  const auto &fresh = std::get<Starting>(startedFromDisabled);
  CHECK(fresh.started == 10);
  CHECK(fresh.settled == first);
  CHECK_FALSE(fresh.retained.has_value());
  CHECK_FALSE(fresh.retry.has_value());

  const Phase failed = Failed{.error = "boom", .retained = retained, .retry = retrySchedule};
  const Phase restarted = next(failed, Connecting{.started = 20, .settled = second});
  REQUIRE(std::holds_alternative<Starting>(restarted));
  const auto &attempt = std::get<Starting>(restarted);
  CHECK(attempt.started == 20);
  CHECK(attempt.settled == second);
  CHECK(attempt.retained == std::optional<Retained>(retained));
  CHECK(attempt.retry == std::optional<mcp_resilience::Retry>(retrySchedule));

  const Starting existing = startingPhase(5, second, retained, retrySchedule);
  const Phase preserved = next(Phase(existing), Connecting{.started = 99, .settled = first});
  CHECK(preserved == Phase(existing));
}

TEST_CASE("MCP lifecycle Settled moves only a starting phase to idle", "[mcp-lifecycle]") {
  const Latch latch;
  const Retained retained = retainedData("echo");
  const Phase started = startingPhase(10, latch, retained);

  const Phase settled = next(started, Settled{});
  REQUIRE(std::holds_alternative<Idle>(settled));
  CHECK(std::get<Idle>(settled).retained == std::optional<Retained>(retained));
  CHECK_FALSE(latch.isOpen());

  const Phase idle = Idle{retained};
  CHECK(next(idle, Settled{}) == idle);
  CHECK(next(Phase(Disabled{}), Settled{}) == Phase(Disabled{}));
  const Phase auth = NeedsAuth{.error = "sign in", .retained = retained};
  CHECK(next(auth, Settled{}) == auth);
  const Phase failed = Failed{.error = "boom", .retained = retained};
  CHECK(next(failed, Settled{}) == failed);
}

TEST_CASE("MCP lifecycle Retain updates or clears retained data per phase", "[mcp-lifecycle]") {
  const Latch latch;
  const Retained first = retainedData("first");
  const Retained second = retainedData("second");
  const mcp_resilience::Retry retrySchedule{.failures = 1, .retryAt = 1'000};
  const Retain clear{std::nullopt};
  const Retain replace{second};

  const Phase started = startingPhase(10, latch, first, retrySchedule);
  const Phase startedReplaced = next(started, replace);
  REQUIRE(std::holds_alternative<Starting>(startedReplaced));
  CHECK(std::get<Starting>(startedReplaced).retained == std::optional<Retained>(second));
  CHECK(std::get<Starting>(startedReplaced).started == 10);
  CHECK(std::get<Starting>(startedReplaced).retry == std::optional<mcp_resilience::Retry>(retrySchedule));
  const Phase startedCleared = next(started, clear);
  REQUIRE(std::holds_alternative<Starting>(startedCleared));
  CHECK_FALSE(std::get<Starting>(startedCleared).retained.has_value());

  const Phase idle = Idle{first};
  CHECK(next(idle, replace) == Phase(Idle{second}));
  CHECK(next(idle, clear) == Phase(Idle{std::nullopt}));

  const Phase failed = Failed{.error = "boom", .retained = first, .retry = retrySchedule};
  // An engaged retention keeps the existing failed phase untouched.
  CHECK(next(failed, replace) == failed);
  const Phase failedCleared = next(failed, clear);
  const auto &clearedFailed = std::get<Failed>(failedCleared);
  CHECK(clearedFailed.error == "boom");
  CHECK_FALSE(clearedFailed.retained.has_value());
  CHECK(clearedFailed.retry == std::optional<mcp_resilience::Retry>(retrySchedule));

  const Phase auth = NeedsAuth{.error = "expired", .retained = first};
  CHECK(next(auth, replace) == auth);
  const Phase authCleared = next(auth, clear);
  REQUIRE(std::holds_alternative<NeedsAuth>(authCleared));
  CHECK(std::get<NeedsAuth>(authCleared).error == "expired");
  CHECK_FALSE(std::get<NeedsAuth>(authCleared).retained.has_value());

  CHECK(next(Phase(Disabled{}), replace) == Phase(Disabled{}));
}

TEST_CASE("MCP lifecycle Reset returns idle with the transition's retained data", "[mcp-lifecycle]") {
  const Retained retained = retainedData("echo");
  const mcp_resilience::Retry retrySchedule{.failures = 3, .retryAt = 3'000};
  const Phase failed = Failed{.error = "boom", .retained = retained, .retry = retrySchedule};
  const Phase reset = next(failed, Reset{retained});
  REQUIRE(std::holds_alternative<Idle>(reset));
  CHECK(std::get<Idle>(reset).retained == std::optional<Retained>(retained));

  const Phase cleared = next(Phase(Disabled{}), Reset{std::nullopt});
  REQUIRE(std::holds_alternative<Idle>(cleared));
  CHECK_FALSE(std::get<Idle>(cleared).retained.has_value());
}

TEST_CASE("MCP lifecycle transitions replace disabled needs-auth and failed phases", "[mcp-lifecycle]") {
  const Latch latch;
  const Retained retained = retainedData("echo");
  const Retained authRetained = retainedData("auth");
  const mcp_resilience::Retry retrySchedule{.failures = 4, .retryAt = 9'000};
  const Phase source = startingPhase(10, latch, retained, retrySchedule);

  const Phase disabledPhase = next(source, Disabled{});
  CHECK(disabledPhase == Phase(Disabled{}));

  const Phase auth = next(source, NeedsAuth{.error = "token expired", .retained = authRetained});
  REQUIRE(std::holds_alternative<NeedsAuth>(auth));
  CHECK(std::get<NeedsAuth>(auth).error == "token expired");
  CHECK(std::get<NeedsAuth>(auth).retained == std::optional<Retained>(authRetained));
  CHECK_FALSE(retry(auth).has_value());

  const Phase failedPhase = next(auth, Failed{.error = "socket closed", .retained = retained, .retry = retrySchedule});
  REQUIRE(std::holds_alternative<Failed>(failedPhase));
  CHECK(std::get<Failed>(failedPhase).error == "socket closed");
  CHECK(std::get<Failed>(failedPhase).retained == std::optional<Retained>(retained));
  CHECK(std::get<Failed>(failedPhase).retry == std::optional<mcp_resilience::Retry>(retrySchedule));
}

TEST_CASE("MCP lifecycle settle opens a starting phase latch once", "[mcp-lifecycle]") {
  const Latch first;
  const Latch second;
  const Phase started = startingPhase(10, first);
  const Phase other = startingPhase(20, second);
  CHECK_FALSE(first.isOpen());
  CHECK_FALSE(second.isOpen());

  settle(started);
  CHECK(first.isOpen());
  CHECK_FALSE(second.isOpen());

  settle(started);
  CHECK(first.isOpen());

  settle(Phase(Idle{}));
  settle(Phase(Disabled{}));
  settle(Phase(NeedsAuth{.error = "sign in"}));
  settle(Phase(Failed{.error = "boom"}));
  CHECK_FALSE(second.isOpen());

  settle(other);
  CHECK(second.isOpen());
}

TEST_CASE("MCP lifecycle phase predicates project retained and retry data", "[mcp-lifecycle]") {
  const Latch latch;
  const Retained data = retainedData("echo");
  const mcp_resilience::Retry retrySchedule{.failures = 2, .retryAt = 2'000};
  const Phase started = startingPhase(10, latch, data, retrySchedule);

  REQUIRE(starting(started).has_value());
  CHECK(starting(Phase(Idle{})).has_value() == false);
  CHECK(starting(Phase(Disabled{})).has_value() == false);
  CHECK(starting(Phase(NeedsAuth{.error = "e"})).has_value() == false);
  CHECK(starting(Phase(Failed{.error = "e"})).has_value() == false);

  CHECK_FALSE(disabled(started));
  CHECK_FALSE(disabled(Phase(Idle{})));
  CHECK(disabled(Phase(Disabled{})));
  CHECK_FALSE(disabled(Phase(NeedsAuth{.error = "e"})));
  CHECK_FALSE(disabled(Phase(Failed{.error = "e"})));

  CHECK_FALSE(needsAuth(started));
  CHECK_FALSE(needsAuth(Phase(Idle{})));
  CHECK_FALSE(needsAuth(Phase(Disabled{})));
  CHECK(needsAuth(Phase(NeedsAuth{.error = "e"})));
  CHECK_FALSE(needsAuth(Phase(Failed{.error = "e"})));

  CHECK(retained(started) == std::optional<Retained>(data));
  CHECK(retained(Phase(Idle{data})) == std::optional<Retained>(data));
  CHECK(retained(Phase(NeedsAuth{.error = "e", .retained = data})) == std::optional<Retained>(data));
  CHECK(retained(Phase(Failed{.error = "e", .retained = data})) == std::optional<Retained>(data));
  CHECK_FALSE(retained(Phase(Disabled{})).has_value());
  CHECK_FALSE(retained(Phase(Idle{})).has_value());

  CHECK(retry(started) == std::optional<mcp_resilience::Retry>(retrySchedule));
  CHECK(retry(Phase(Failed{.error = "e", .retry = retrySchedule})) ==
        std::optional<mcp_resilience::Retry>(retrySchedule));
  CHECK_FALSE(retry(Phase(Idle{})).has_value());
  CHECK_FALSE(retry(Phase(Disabled{})).has_value());
  CHECK_FALSE(retry(Phase(NeedsAuth{.error = "e"})).has_value());
}

TEST_CASE("MCP lifecycle offline status maps every phase", "[mcp-lifecycle]") {
  const Latch latch;
  CHECK(offline(startingPhase(10, latch)) == OfflineStatus{"pending", std::nullopt});
  CHECK(offline(Phase(Idle{})) == OfflineStatus{"pending", std::nullopt});
  CHECK(offline(Phase(Disabled{})) == OfflineStatus{"disabled", std::nullopt});
  CHECK(offline(Phase(NeedsAuth{.error = "token expired"})) ==
        OfflineStatus{"needs_auth", std::string("token expired")});
  CHECK(offline(Phase(Failed{.error = "socket closed"})) ==
        OfflineStatus{"failed", std::string("socket closed")});
}

TEST_CASE("MCP lifecycle unavailable explains each disconnected phase", "[mcp-lifecycle]") {
  const Latch latch;
  const mcp_resilience::Retry retrySchedule{.failures = 1, .retryAt = 1'000};

  CHECK(unavailable("srv", Phase(Failed{.error = "socket closed", .retry = retrySchedule})) ==
        "MCP server \"srv\" lost its connection: socket closed. It reconnects on the next call; try again "
        "shortly.");
  CHECK(unavailable("srv", Phase(Failed{.error = "boom"})) ==
        "MCP server \"srv\" is not connected: boom. Reconnect it from /mcps.");
  CHECK(unavailable("srv", Phase(NeedsAuth{.error = "token expired"})) ==
        "MCP server \"srv\" needs authentication: token expired. Sign in from /mcps.");
  CHECK(unavailable("srv", Phase(Disabled{})) == "MCP server \"srv\" is disabled.");
  CHECK(unavailable("srv", startingPhase(10, latch)) == "MCP server \"srv\" is not connected.");
  CHECK(unavailable("srv", Phase(Idle{})) == "MCP server \"srv\" is not connected.");
}
