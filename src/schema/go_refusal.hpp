#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lazycode::schema::go_refusal {

enum class ActionKind { renew, pay, update_payment, resume, extra_usage, upgrade, add_balance };
std::string_view toString(ActionKind kind);
std::optional<ActionKind> actionKindFromString(std::string_view value);

struct Action {
  ActionKind kind;
  std::string url;

  bool operator==(const Action &) const = default;
};

enum class FundingSource { go_balance, balance };
enum class Reason { none, upcoming, lapsed, paused, ended };

std::string_view toString(Reason reason);
std::string_view toString(FundingSource source);

// What OpenCode Console's Go refusal says in its envelope's top-level
// metadata, from a provider error body.
struct Info {
  std::optional<std::string> workspace;
  std::optional<Reason> reason;
  std::optional<int64_t> resumesAt;  // epoch milliseconds
  std::optional<std::string> limitName;
  std::optional<std::string> product;
  std::optional<FundingSource> source;
  std::optional<Action> action;
  std::optional<Action> secondary;
};

std::optional<Info> decode(const std::optional<std::string> &body);

// The plan a refusal's product names: Go, Go Plus or Go Teams.
std::string planName(const std::optional<std::string> &product);

// The workspace's Go page in OpenCode Console, or Console's own Go page.
std::string goPage(const std::optional<std::string> &workspace);

// Parses an ISO-8601 timestamp like Date.parse; nothing when unparseable.
std::optional<int64_t> parseDate(std::string_view value);

}  // namespace lazycode::schema::go_refusal
