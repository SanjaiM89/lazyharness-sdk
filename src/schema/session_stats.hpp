#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/model.hpp"
#include "schema/money.hpp"
#include "schema/token_usage.hpp"

namespace lazycode::schema::session_stats {

struct Activity {
  std::string date;
  int64_t steps = 0;

  bool operator==(const Activity &) const = default;
};

struct ModelUsage {
  model::Ref model;
  int64_t steps = 0;
  token_usage::Info tokens;
  money::USD cost = 0;

  bool operator==(const ModelUsage &) const = default;
};

struct ToolUsage {
  std::string name;
  int64_t calls = 0;
  int64_t succeeded = 0;
  int64_t failed = 0;
  int64_t unfinished = 0;
  std::optional<double> durationP50;

  bool operator==(const ToolUsage &) const = default;
};

enum class ToolMode { none, summary, detail };
std::string_view toString(ToolMode value);
std::optional<ToolMode> toolModeFromString(std::string_view value);

struct ToolTotals {
  int64_t calls = 0;
  int64_t succeeded = 0;
  int64_t failed = 0;
  int64_t unfinished = 0;

  bool operator==(const ToolTotals &) const = default;
};

struct Tools {
  ToolMode mode = ToolMode::none;
  std::optional<ToolTotals> totals;
  std::vector<ToolUsage> usage;

  bool operator==(const Tools &) const = default;
};

struct Info {
  struct Range {
    // Epoch milliseconds.
    double from = 0;
    double to = 0;

    bool operator==(const Range &) const = default;
  } range;
  int64_t sessions = 0;
  int64_t subagents = 0;
  int64_t prompts = 0;
  int64_t steps = 0;
  token_usage::Info tokens;
  money::USD cost = 0;
  Tools tools;
  int64_t activeDays = 0;
  int64_t streak = 0;
  std::vector<Activity> activity;
  std::vector<ModelUsage> models;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::session_stats

namespace lazycode::schema {

template <>
struct Codec<session_stats::ToolMode> {
  static session_stats::ToolMode decode(const Json &value);
  static Json encode(session_stats::ToolMode value);
};

template <>
struct Codec<session_stats::Tools> {
  static session_stats::Tools decode(const Json &value);
  static Json encode(const session_stats::Tools &value);
};

template <>
struct Codec<session_stats::Info> {
  static session_stats::Info decode(const Json &value);
  static Json encode(const session_stats::Info &value);
};

}  // namespace lazycode::schema
