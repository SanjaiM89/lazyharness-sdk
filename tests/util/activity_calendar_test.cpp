#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <set>
#include <string>
#include <vector>

#include "util/activity_calendar.hpp"

using namespace lazycode::util;

namespace {

int64_t localMs(int year, int month /*0-based*/, int day) {
  std::tm broken{};
  broken.tm_year = year - 1900;
  broken.tm_mon = month;
  broken.tm_mday = day;
  broken.tm_hour = 0;
  broken.tm_isdst = -1;
  return static_cast<int64_t>(std::mktime(&broken)) * 1000;
}

ActivityInput baseInput() {
  return ActivityInput{
      .activity = {{"2026-01-01", 1}, {"2026-01-02", 50}},
      .from = localMs(2026, 0, 1),
      .to = localMs(2026, 0, 8),
      .maxWeeks = 53,
  };
}

std::vector<ActivityDay> flat(const ActivityCalendar &calendar) {
  std::vector<ActivityDay> days;
  for (const auto &week : calendar.weeks) {
    for (const auto &day : week) days.push_back(day);
  }
  return days;
}

}  // namespace

TEST_CASE("aligns Monday-first weeks and excludes cells outside the end-exclusive range", "[activity-calendar]") {
  const ActivityCalendar calendar = activityCalendar(baseInput());
  REQUIRE_FALSE(calendar.clipped);
  REQUIRE(calendar.weeks.size() == 2);
  REQUIRE(calendar.weeks[0][0] == ActivityDay{"2025-12-29", 0, -1});
  REQUIRE(calendar.weeks[0][3] == ActivityDay{"2026-01-01", 1, 2});
  REQUIRE(calendar.weeks[0][4] == ActivityDay{"2026-01-02", 50, 4});
  REQUIRE(calendar.weeks[1][2] == ActivityDay{"2026-01-07", 0, 0});
  REQUIRE(calendar.weeks[1][3].level == -1);
  REQUIRE(calendar.months == std::vector<ActivityMonth>{{0, "Jan", 2}});
}

TEST_CASE("clips to the latest weeks and keeps empty days distinct from out-of-range cells", "[activity-calendar]") {
  ActivityInput input = baseInput();
  input.activity = {};
  input.maxWeeks = 1;
  const ActivityCalendar calendar = activityCalendar(input);
  REQUIRE(calendar.clipped);
  REQUIRE(calendar.weeks.size() == 1);
  REQUIRE(calendar.weeks[0][0] == ActivityDay{"2026-01-05", 0, 0});
  REQUIRE(calendar.weeks[0][3].level == -1);
}

TEST_CASE("caps long histories at 53 weeks", "[activity-calendar]") {
  ActivityInput input = baseInput();
  input.from = localMs(2020, 0, 1);
  input.maxWeeks = 200;
  const ActivityCalendar calendar = activityCalendar(input);
  REQUIRE(calendar.clipped);
  REQUIRE(calendar.weeks.size() == 53);
  REQUIRE(calendar.weeks.back()[2].date == "2026-01-07");
  int span = 0;
  for (const auto &month : calendar.months) span += month.span;
  REQUIRE(span == 53);
}

TEST_CASE("returns month positions and spans for partial first and last months", "[activity-calendar]") {
  ActivityInput input = baseInput();
  input.from = localMs(2026, 3, 29);
  input.to = localMs(2026, 4, 20);
  const ActivityCalendar calendar = activityCalendar(input);
  REQUIRE(calendar.months == std::vector<ActivityMonth>{{0, "Apr", 1}, {1, "May", 3}});

  input.from = localMs(2026, 3, 1);
  input.to = localMs(2026, 3, 2);
  const ActivityCalendar partial = activityCalendar(input);
  REQUIRE(partial.months == std::vector<ActivityMonth>{{0, "Apr", 1}});
}

TEST_CASE("places month labels across a year boundary", "[activity-calendar]") {
  ActivityInput input = baseInput();
  input.from = localMs(2025, 11, 22);
  input.to = localMs(2026, 0, 12);
  const ActivityCalendar calendar = activityCalendar(input);
  REQUIRE(calendar.months == std::vector<ActivityMonth>{{0, "Dec", 1}, {1, "Jan", 2}});
}

TEST_CASE("keeps exactly seven distinct cells per week across DST and leap days", "[activity-calendar]") {
  ActivityInput input{
      .activity = {{"2024-02-29", 1}, {"2024-03-10", 1}},
      .from = localMs(2024, 1, 26),
      .to = localMs(2024, 2, 12),
      .maxWeeks = 53,
  };
  const ActivityCalendar calendar = activityCalendar(input);
  REQUIRE(calendar.weeks.size() == 3);
  std::vector<std::string> active;
  std::set<std::string> distinct;
  for (const auto &day : flat(calendar)) {
    distinct.insert(day.date);
    if (day.steps > 0) active.push_back(day.date);
  }
  REQUIRE(active == std::vector<std::string>{"2024-02-29", "2024-03-10"});
  REQUIRE(distinct.size() == 21);
}

TEST_CASE("uses the highest intensity for a single distinct positive count", "[activity-calendar]") {
  ActivityInput input = baseInput();
  for (auto &entry : input.activity) entry.steps = 10;
  const ActivityCalendar calendar = activityCalendar(input);
  std::vector<int> levels;
  for (const auto &day : flat(calendar)) {
    if (day.steps > 0) levels.push_back(day.level);
  }
  REQUIRE(levels == std::vector<int>{4, 4});
}

TEST_CASE("ranks distinct activity counts in four levels", "[activity-calendar]") {
  ActivityInput input = baseInput();
  input.to = localMs(2026, 0, 10);
  input.activity.clear();
  for (int index = 1; index <= 8; index++) {
    input.activity.push_back({"2026-01-0" + std::to_string(index), index});
  }
  const ActivityCalendar calendar = activityCalendar(input);
  std::vector<int> levels;
  for (const auto &day : flat(calendar)) {
    if (day.steps > 0) levels.push_back(day.level);
  }
  REQUIRE(levels == std::vector<int>{1, 1, 2, 2, 3, 3, 4, 4});
}

TEST_CASE("keeps intensity relative to the requested range when older weeks are clipped", "[activity-calendar]") {
  ActivityInput input = baseInput();
  input.maxWeeks = 1;
  input.activity = {{"2026-01-01", 50}, {"2026-01-05", 1}};
  const ActivityCalendar calendar = activityCalendar(input);
  REQUIRE(calendar.weeks[0][0].level == 2);
}

TEST_CASE("returns an empty calendar for an empty range", "[activity-calendar]") {
  ActivityInput input = baseInput();
  input.to = input.from;
  input.activity = {};
  const ActivityCalendar calendar = activityCalendar(input);
  REQUIRE(calendar.weeks.empty());
  REQUIRE(calendar.months.empty());
  REQUIRE_FALSE(calendar.clipped);
}
