#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "util/handoff_signal.hpp"

using namespace lazycode::util::server_handoff;

TEST_CASE("is active from begin until it expires or is cleared", "[handoff-signal]") {
  std::int64_t now = 1000;
  auto handoff = make(Options{10'000, [&now]() { return now; }});
  REQUIRE_FALSE(handoff.active());

  handoff.begin();
  REQUIRE(handoff.active());
  now += 9999;
  REQUIRE(handoff.active());
  now += 1;
  REQUIRE_FALSE(handoff.active());

  handoff.begin();
  handoff.clear();
  REQUIRE_FALSE(handoff.active());
  // Clearing and beginning again starts a fresh lifetime.
  handoff.begin();
  now += 9999;
  REQUIRE(handoff.active());
}

TEST_CASE("uses the two-minute default lifetime and exposes the refusal message", "[handoff-signal]") {
  REQUIRE(TTL_MS == 120'000);
  REQUIRE(REFUSED ==
          "The server is restarting, so this Code Mode script was not started. Run it again after the restart.");
  std::int64_t now = 0;
  auto handoff = make(Options{TTL_MS, [&now]() { return now; }});
  handoff.begin();
  now = TTL_MS - 1;
  REQUIRE(handoff.active());
  now = TTL_MS;
  REQUIRE_FALSE(handoff.active());
}
