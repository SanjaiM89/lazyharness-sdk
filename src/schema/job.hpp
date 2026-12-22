#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/session_id.hpp"
#include "schema/shell_persistent.hpp"

namespace lazycode::schema::job {

enum class Kind { shell, subagent, image, video, codemode };
std::string_view toString(Kind value);

enum class Status { running, completed, error, cancelled };
std::string_view toString(Status value);
std::optional<Status> statusFromString(std::string_view value);

struct Time {
  // Start time in milliseconds since the Unix epoch.
  double started = 0;
  // Completion time in milliseconds since the Unix epoch.
  std::optional<double> completed;

  bool operator==(const Time &) const = default;
};

struct Progress {
  // Completed units of work (0..1 fraction when total is omitted).
  std::optional<double> progress;
  std::optional<double> total;
  std::optional<std::string> message;
  std::optional<std::string> phase;
  std::optional<double> etaSeconds;
  std::optional<std::vector<std::string>> previews;

  bool operator==(const Progress &) const = default;
};

// The fields every job shares.
struct Base {
  std::string id;
  session_id::SessionID sessionID;
  Status status = Status::running;
  std::optional<std::string> title;
  Time time;
  std::optional<Progress> progress;

  bool operator==(const Base &) const = default;
};

struct Shell {
  Base base;
  std::string shellID;
  std::string command;
  shell_persistent::Fields persistent;

  bool operator==(const Shell &) const = default;
};

struct Subagent {
  Base base;
  session_id::SessionID childSessionID;
  std::string agent;
  std::string description;

  bool operator==(const Subagent &) const = default;
};

struct Image {
  Base base;
  std::string path;
  std::string model;

  bool operator==(const Image &) const = default;
};

struct Video {
  Base base;
  std::string path;

  bool operator==(const Video &) const = default;
};

struct CodeMode {
  Base base;

  bool operator==(const CodeMode &) const = default;
};

using Info = std::variant<Shell, Subagent, Image, Video, CodeMode>;

namespace events {

// A background job started, moved to the background, or ended. Experimental.
const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::job

namespace lazycode::schema {

template <>
struct Codec<job::Status> {
  static job::Status decode(const Json &value);
  static Json encode(job::Status value);
};

template <>
struct Codec<job::Info> {
  static job::Info decode(const Json &value);
  static Json encode(const job::Info &value);
};

}  // namespace lazycode::schema
