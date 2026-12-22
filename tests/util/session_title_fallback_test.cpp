#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>

#include "util/session_title_fallback.hpp"

using namespace lazycode::util::session_title_fallback;

namespace {

Info rootInfo() { return Info{.title = std::nullopt, .parentID = std::nullopt, .time = Info::Time{0}}; }
Info childInfo() {
  Info info = rootInfo();
  info.parentID = "ses_parent";
  return info;
}

}  // namespace

TEST_CASE("supplies timestamped compatibility titles", "[session-title-fallback]") {
  REQUIRE(withTimestampedFallback(rootInfo()) == "New session - 1970-01-01T00:00:00.000Z");
  REQUIRE(withTimestampedFallback(childInfo()) == "Child session - 1970-01-01T00:00:00.000Z");
  Info titled = rootInfo();
  titled.title = "Generated title";
  REQUIRE(withTimestampedFallback(titled) == "Generated title");
  titled.title = "";
  REQUIRE(withTimestampedFallback(titled) == "");
}

TEST_CASE("supplies compact display labels", "[session-title-fallback]") {
  REQUIRE(displayLabel({std::nullopt, std::nullopt}) == "New session");
  REQUIRE(displayLabel({std::nullopt, "ses_parent"}) == "Child session");
  REQUIRE(displayLabel({"", "ses_parent"}) == "Child session");
  REQUIRE(displayLabel({"New session - 2026-07-30T18:45:03.662Z", std::nullopt}) == "New session");
  REQUIRE(displayLabel({"Child session - 2026-07-30T18:45:03.662Z", std::nullopt}) == "Child session");
  REQUIRE(displayLabel({"Generated title", std::nullopt}) == "Generated title");
}

TEST_CASE("recognizes historical fallback titles", "[session-title-fallback]") {
  REQUIRE(isFallbackTitle(std::nullopt));
  REQUIRE(isFallbackTitle("New session - 2026-07-30T18:45:03.662Z"));
  REQUIRE(isFallbackTitle("Child session - 2026-07-30T18:45:03.662Z"));
  REQUIRE_FALSE(isFallbackTitle(""));
  REQUIRE_FALSE(isFallbackTitle("New session - custom"));
}

TEST_CASE("recognizes only the fallback associated with a session", "[session-title-fallback]") {
  REQUIRE(isExactRootFallback({std::nullopt, Info::Time{0}}));
  REQUIRE(isExactRootFallback({"New session - 1970-01-01T00:00:00.000Z", Info::Time{0}}));
  REQUIRE_FALSE(isExactRootFallback({"New session - 2099-01-01T00:00:00.000Z", Info::Time{0}}));
  REQUIRE_FALSE(isExactRootFallback({"Child session - 1970-01-01T00:00:00.000Z", Info::Time{0}}));
}
