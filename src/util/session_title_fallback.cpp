#include "util/session_title_fallback.hpp"

#include <cstdio>
#include <ctime>
#include <regex>

namespace lazycode::util::session_title_fallback {
namespace {

const std::regex &pattern() {
  static const std::regex value(
      R"(^(New session|Child session) - \d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{3}Z$)");
  return value;
}

std::string fallback(const std::optional<std::string> &parentID, const Info::Time &time) {
  return std::string(parentID ? "Child" : "New") + " session - " + isoString(time.created);
}

}  // namespace

std::string isoString(int64_t millis) {
  const int64_t seconds = millis / 1000;
  int64_t remainder = millis % 1000;
  if (remainder < 0) remainder += 1000;
  const std::time_t time = static_cast<std::time_t>(seconds - (millis % 1000 < 0 ? 1 : 0));
  std::tm broken{};
  gmtime_r(&time, &broken);
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", broken.tm_year + 1900, broken.tm_mon + 1,
                broken.tm_mday, broken.tm_hour, broken.tm_min, broken.tm_sec, static_cast<int>(remainder));
  return buffer;
}

std::string withTimestampedFallback(const Info &info) {
  if (info.title) return *info.title;
  return fallback(info.parentID, info.time);
}

std::string displayLabel(const LabelInfo &info) {
  if (!info.title || info.title->empty()) return info.parentID ? "Child session" : "New session";
  std::smatch match;
  if (std::regex_match(*info.title, match, pattern())) return match[1].str();
  return *info.title;
}

bool isFallbackTitle(const std::optional<std::string> &title) {
  return !title || std::regex_match(*title, pattern());
}

bool isExactRootFallback(const RootInfo &info) {
  return !info.title || *info.title == fallback(std::nullopt, info.time);
}

}  // namespace lazycode::util::session_title_fallback
