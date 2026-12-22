#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace lazycode::util {

struct ActivityEntry {
  std::string date;
  int steps;
};

struct ActivityInput {
  std::vector<ActivityEntry> activity;
  int64_t from;
  int64_t to;
  double maxWeeks;
};

struct ActivityDay {
  std::string date;
  int steps;
  int level;

  bool operator==(const ActivityDay &) const = default;
};

struct ActivityMonth {
  int week;
  std::string label;
  int span;

  bool operator==(const ActivityMonth &) const = default;
};

struct ActivityCalendar {
  std::vector<std::array<ActivityDay, 7>> weeks;
  std::vector<ActivityMonth> months;
  bool clipped;
};

ActivityCalendar activityCalendar(const ActivityInput &input);

}  // namespace lazycode::util
