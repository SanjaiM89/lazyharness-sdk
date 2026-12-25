#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "util/session_inbox_plan.hpp"
#include "util/session_runner_reach.hpp"

using namespace lazycode::util::session_inbox_plan;
using lazycode::schema::session_inbox::Delivery;
using lazycode::schema::session_inbox::MovePayload;

namespace {

constexpr Reach reaches[] = {Reach::steer, Reach::control, Reach::input};

Promotion prompt(const std::string &name, Delivery delivery) {
  return Promotion{"msg_" + name, Promotion::Type::user, delivery, std::nullopt};
}

Promotion synthetic(const std::string &name, Delivery delivery) {
  return Promotion{"msg_" + name, Promotion::Type::synthetic, delivery, std::nullopt};
}

Promotion compaction(const std::string &name, Delivery delivery) {
  return Promotion{"msg_" + name, Promotion::Type::compaction, delivery, std::nullopt};
}

Promotion move(const std::string &name, Delivery delivery) {
  return Promotion{"msg_" + name, Promotion::Type::move, delivery,
                   MovePayload{{"/moved", std::nullopt}, std::string(lazycode::schema::project_id::Global),
                               std::nullopt}};
}

}  // namespace

TEST_CASE("nothing pending is empty at every reach", "[session-inbox-plan]") {
  for (const auto reach : reaches) REQUIRE(plan({}, reach) == Boundary{Empty{}});
}

TEST_CASE("promotes every steered prompt together, at every reach", "[session-inbox-plan]") {
  const std::vector<Promotion> steers = {prompt("a", Delivery::steer), synthetic("b", Delivery::steer)};
  for (const auto reach : reaches) {
    const auto result = plan(steers, reach);
    REQUIRE(result == Boundary{Promote{steers}});
    REQUIRE(drainable(result));
    REQUIRE(head(result) == steers[0]);
  }
}

TEST_CASE("a steered compaction goes ahead of earlier steered prompts", "[session-inbox-plan]") {
  const std::vector<Promotion> pending = {prompt("a", Delivery::steer), compaction("c", Delivery::steer),
                                          prompt("b", Delivery::steer)};
  for (const auto reach : reaches) REQUIRE(plan(pending, reach) == Boundary{Control{compaction("c", Delivery::steer)}});
}

TEST_CASE("a steered compaction is never pulled across a steered move", "[session-inbox-plan]") {
  for (const auto reach : reaches) {
    REQUIRE(plan({prompt("a", Delivery::steer), move("m", Delivery::steer), compaction("c", Delivery::steer)}, reach) ==
            Boundary{Promote{{prompt("a", Delivery::steer)}}});
    REQUIRE(plan({move("m", Delivery::steer), compaction("c", Delivery::steer)}, reach) ==
            Boundary{Control{move("m", Delivery::steer)}});
    REQUIRE(plan({prompt("a", Delivery::steer), compaction("c", Delivery::steer), move("m", Delivery::steer)}, reach) ==
            Boundary{Control{compaction("c", Delivery::steer)}});
  }
}

TEST_CASE("steered prompts stop at a steered move", "[session-inbox-plan]") {
  const std::vector<Promotion> pending = {prompt("a", Delivery::steer), prompt("b", Delivery::steer),
                                          move("m", Delivery::steer), prompt("d", Delivery::steer)};
  REQUIRE(plan(pending, Reach::steer) ==
          Boundary{Promote{{prompt("a", Delivery::steer), prompt("b", Delivery::steer)}}});
}

TEST_CASE("steers go ahead of earlier queued input", "[session-inbox-plan]") {
  const std::vector<Promotion> pending = {prompt("q", Delivery::queue), compaction("qc", Delivery::queue),
                                          prompt("s", Delivery::steer)};
  for (const auto reach : reaches) {
    REQUIRE(plan(pending, reach) == Boundary{Promote{{prompt("s", Delivery::steer)}}});
  }
  REQUIRE(plan({prompt("q", Delivery::queue), compaction("c", Delivery::steer)}, Reach::steer) ==
          Boundary{Control{compaction("c", Delivery::steer)}});
}

TEST_CASE("an input boundary promotes exactly one queued prompt", "[session-inbox-plan]") {
  const std::vector<Promotion> pending = {prompt("q1", Delivery::queue), synthetic("q2", Delivery::queue)};
  REQUIRE(plan(pending, Reach::input) == Boundary{Promote{{prompt("q1", Delivery::queue)}}});
}

TEST_CASE("queued prompts stay parked under steer and control reach", "[session-inbox-plan]") {
  const std::vector<Promotion> pending = {prompt("q1", Delivery::queue), compaction("qc", Delivery::queue)};
  REQUIRE(plan(pending, Reach::steer) == Boundary{Parked{}});
  REQUIRE(plan(pending, Reach::control) == Boundary{Parked{}});
}

TEST_CASE("a queued control at the queue head needs control or input reach", "[session-inbox-plan]") {
  for (const auto &control : {compaction("qc", Delivery::queue), move("qm", Delivery::queue)}) {
    const std::vector<Promotion> pending = {control, prompt("q", Delivery::queue)};
    REQUIRE(plan(pending, Reach::steer) == Boundary{Parked{}});
    REQUIRE(plan(pending, Reach::control) == Boundary{Control{control}});
    REQUIRE(plan(pending, Reach::input) == Boundary{Control{control}});
  }
}

TEST_CASE("follows position, entry and the drain's promotable input", "[session-runner-reach]") {
  using namespace lazycode::util::session_runner_reach;
  const auto fresh = Position::fresh(false);
  const auto forced = Position::fresh(true);
  const auto between = Position::betweenTurns();
  const auto continuing = Position::continued(2);
  for (const auto &at : {fresh, forced, between}) {
    for (const bool entering : {true, false}) {
      REQUIRE(reach(at, entering, Promotable::input) == Reach::input);
      REQUIRE(reach(at, entering, Promotable::steer) == Reach::control);
    }
  }
  for (const auto promotable : {Promotable::input, Promotable::steer}) {
    REQUIRE(reach(continuing, true, promotable) == Reach::control);
    REQUIRE(reach(continuing, false, promotable) == Reach::steer);
  }
}
