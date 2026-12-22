#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace lazycode::util::session_title_fallback {

struct Info {
  std::optional<std::string> title;
  std::optional<std::string> parentID;
  struct Time {
    int64_t created;
  } time;
};

struct LabelInfo {
  std::optional<std::string> title;
  std::optional<std::string> parentID;
};

struct RootInfo {
  std::optional<std::string> title;
  Info::Time time;
};

// Supplies the timestamped title required by compatibility surfaces.
std::string withTimestampedFallback(const Info &info);

// Supplies a compact human label and collapses historical timestamped
// fallbacks.
std::string displayLabel(const LabelInfo &info);

// Recognizes missing and historical root or child fallback titles.
bool isFallbackTitle(const std::optional<std::string> &title);

// Recognizes a missing title or the exact root fallback for this session.
bool isExactRootFallback(const RootInfo &info);

// ISO 8601 UTC timestamp with milliseconds, like Date.prototype.toISOString.
std::string isoString(int64_t millis);

}  // namespace lazycode::util::session_title_fallback
