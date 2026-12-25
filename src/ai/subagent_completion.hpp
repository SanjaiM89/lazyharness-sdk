#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/job.hpp"
#include "schema/session_message.hpp"

namespace lazycode::ai::subagent_completion {

inline constexpr const char *NO_TEXT = "Subagent completed without a text response.";

struct RunningCodeMode {
  std::string sessionID;
  std::string jobID;

  bool operator==(const RunningCodeMode &) const = default;
};

struct RunningShell {
  std::string sessionID;
  std::string shellID;
  std::string command;

  bool operator==(const RunningShell &) const = default;
};

struct RunningImage {
  std::string sessionID;
  std::string path;
  std::string model;

  bool operator==(const RunningImage &) const = default;
};

struct RunningVideo {
  std::string sessionID;
  std::string path;

  bool operator==(const RunningVideo &) const = default;
};

struct RunningSubagent {
  std::string sessionID;
  std::string childSessionID;
  std::string agent;
  std::string description;

  bool operator==(const RunningSubagent &) const = default;
};

using RunningBackgroundItem =
    std::variant<RunningCodeMode, RunningShell, RunningImage, RunningVideo, RunningSubagent>;

struct SubagentRecovery {
  std::string parentSessionID;
  std::string childSessionID;
  std::string agent;
  std::string description;
  std::optional<std::vector<RunningBackgroundItem>> outstanding;
  std::optional<double> afterSeq;

  bool operator==(const SubagentRecovery &) const = default;
};

struct SyntheticInput {
  std::optional<std::string> id;
  std::string sessionID;
  std::string text;
  std::optional<std::string> description;
  std::optional<schema::session_message::Metadata> metadata;

  bool operator==(const SyntheticInput &) const = default;
};

struct DeliverInput {
  schema::job::Status status = schema::job::Status::running;
  std::optional<std::string> output;
  std::optional<std::string> error;
  std::optional<std::string> notificationID;
  SubagentRecovery recovery;

  bool operator==(const DeliverInput &) const = default;
};

struct DeliverOptions {
  bool join = false;

  bool operator==(const DeliverOptions &) const = default;
};

struct Delivery {
  std::optional<SyntheticInput> synthetic;
  std::optional<std::string> completedBackground;

  bool operator==(const Delivery &) const = default;
};

std::string text(const schema::session_message::Info *message);
std::string text(const std::optional<schema::session_message::Info> &message);

// Joins the text of one or more assistant messages in order with a blank line,
// or NO_TEXT when none has text.
std::string texts(const std::vector<schema::session_message::Info> &messages);

// `value` on one line, with runs of whitespace collapsed.
std::string clean(const std::string &value);

// `value` cut to at most `max` characters, ending with an ellipsis when cut,
// never splitting a surrogate pair.
std::string truncate(const std::string &value, int64_t max);

std::string line(const RunningBackgroundItem &item, const std::string &owner);

std::string formatBody(const std::string &body, const std::string &childSessionID,
                       const std::optional<std::vector<RunningBackgroundItem>> &background = std::nullopt);

// Produces the synthetic report for a finished subagent job and acknowledges its
// background notification. A running job produces nothing.
Delivery deliver(const DeliverInput &input, const DeliverOptions &options = {});

}  // namespace lazycode::ai::subagent_completion
