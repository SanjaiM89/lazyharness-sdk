#pragma once

#include <optional>
#include <string>

#include "schema/codec.hpp"
#include "schema/shell.hpp"

namespace lazycode::util::shell_result {

using Json = lazycode::schema::Json;

struct Capture {
  std::string output;
  bool truncated = false;
  std::optional<std::string> killed;
};

struct Result {
  lazycode::schema::shell::Info info;
  std::optional<Capture> capture;
};

struct Output {
  std::string output;
  bool truncated = false;
  std::optional<double> exit;
  std::optional<std::string> signal;
  std::optional<bool> timeout;
  std::optional<std::string> killed;

  bool operator==(const Output &) const = default;
};

struct Interrupted {
  std::string output;
  std::string notice;
  std::string message;

  bool operator==(const Interrupted &) const = default;
};

struct NotificationInput {
  std::string shellID;
  std::optional<std::string> jobID;
  std::string command;
  std::string state;
  std::string text;
  std::optional<Output> output;
};

struct Notification {
  std::string text;
  Json metadata;

  bool operator==(const Notification &) const = default;
};

// What the model reads for a command that printed nothing; the output itself
// stays empty.
std::string noOutput(std::optional<double> exit = std::nullopt);

const lazycode::schema::shell::Output &unavailable();

Output output(const Result &result);
Interrupted interrupted(const Result &result);

std::optional<std::string> notice(const Output &output, std::optional<double> timeout = std::nullopt);

Json metadata(const Output &output);
Json backgroundMetadata(const Output &output);

Notification notification(const NotificationInput &input);
Notification userNotification(const Result &result);

}  // namespace lazycode::util::shell_result
