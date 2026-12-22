#include "util/activity_calendar.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include <set>
#include <tuple>

namespace lazycode::util {
namespace {

using std::chrono::days;
using std::chrono::sys_days;

constexpr int64_t dayMillis = 86400000;

struct CivilDate {
  int year;
  int month;  // 1-12
  int day;
};

// Local calendar date of an epoch-millisecond timestamp, like new Date(ms).
CivilDate localDate(int64_t millis) {
  const std::time_t seconds = static_cast<std::time_t>(millis / 1000);
  std::tm broken{};
  localtime_r(&seconds, &broken);
  return {broken.tm_year + 1900, broken.tm_mon + 1, broken.tm_mday};
}

// Days since the epoch for a UTC calendar date, like Date.UTC(...) / 86400000.
int64_t utcOrdinal(int year, int month, int day) {
  const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)},
                                        std::chrono::day{static_cast<unsigned>(day)}};
  return sys_days{date}.time_since_epoch().count();
}

CivilDate utcDate(int64_t ordinal) {
  const std::chrono::year_month_day date{sys_days{days{ordinal}}};
  return {static_cast<int>(date.year()), static_cast<int>(static_cast<unsigned>(date.month())),
          static_cast<int>(static_cast<unsigned>(date.day()))};
}

std::string isoDate(int64_t ordinal) {
  const CivilDate date = utcDate(ordinal);
  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d", date.year, date.month, date.day);
  return buffer;
}

// Date.prototype.getUTCDay: Sunday is 0.
int utcDayOfWeek(int64_t ordinal) { return static_cast<int>(((ordinal % 7) + 4 + 7) % 7); }

const char *monthShort(int month) {
  static const char *names[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                               "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  return names[month - 1];
}

int64_t ordinal(double time) {
  const CivilDate date = localDate(static_cast<int64_t>(time));
  return utcOrdinal(date.year, date.month, date.day);
}

}  // namespace

ActivityCalendar activityCalendar(const ActivityInput &input) {
  const int64_t from = ordinal(static_cast<double>(input.from));
  const int64_t to = ordinal(static_cast<double>(input.to - 1));
  const int64_t monday = from - ((utcDayOfWeek(from) + 6) % 7);
  const int64_t total = input.to <= input.from ? 0 : (to - monday) / 7 + 1;
  const int64_t count =
      std::min<int64_t>({total, 53, std::max<int64_t>(1, static_cast<int64_t>(std::floor(input.maxWeeks)))});
  const int64_t start = monday + std::max<int64_t>(0, total - count) * 7;

  std::map<std::string, int> values;
  for (const auto &entry : input.activity) values[entry.date] = entry.steps;

  std::set<int> unique;
  for (const auto &[date, steps] : values) {
    (void)date;
    if (steps > 0) unique.insert(steps);
  }
  const std::vector<int> levels(unique.begin(), unique.end());

  ActivityCalendar calendar;
  calendar.weeks.resize(static_cast<size_t>(count));
  for (int64_t week = 0; week < count; week++) {
    for (int64_t day = 0; day < 7; day++) {
      const int64_t date = start + week * 7 + day;
      const std::string key = isoDate(date);
      const auto found = values.find(key);
      const int steps = found == values.end() ? 0 : found->second;
      int level = -1;
      if (date >= from && date <= to) {
        if (steps == 0) {
          level = 0;
        } else {
          const auto position = std::find(levels.begin(), levels.end(), steps) - levels.begin();
          const int64_t scaled = (static_cast<int64_t>(position) + 1) * 4;
          const int64_t length = static_cast<int64_t>(levels.size());
          level = static_cast<int>(std::max<int64_t>(1, (scaled + length - 1) / length));
        }
      }
      calendar.weeks[static_cast<size_t>(week)][static_cast<size_t>(day)] = {key, steps, level};
    }
  }

  for (int64_t week = 0; week < count; week++) {
    const int64_t point = std::min(to, std::max(from, start + week * 7 + 3));
    const CivilDate date = utcDate(point);
    const std::string label = monthShort(date.month);
    if (calendar.months.empty() || calendar.months.back().label != label) {
      calendar.months.push_back({static_cast<int>(week), label, 0});
    }
  }
  for (size_t index = 0; index < calendar.months.size(); index++) {
    const int next = index + 1 < calendar.months.size() ? calendar.months[index + 1].week : static_cast<int>(count);
    calendar.months[index].span = next - calendar.months[index].week;
  }
  calendar.clipped = count < total;
  return calendar;
}

}  // namespace lazycode::util
