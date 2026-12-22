#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::shell {

// A "sh_" prefixed shell identifier.
using ID = std::string;

bool isValidID(std::string_view value);
ID createID();
// Returns id when given, otherwise a fresh ID.
ID ascending(std::optional<ID> id = std::nullopt);

enum class Status { running, exited, timeout, killed };
std::string_view toString(Status value);
std::optional<Status> statusFromString(std::string_view value);

struct Time {
  // Start time in milliseconds since the Unix epoch.
  double started = 0;
  // Completion time in milliseconds since the Unix epoch.
  std::optional<double> completed;

  bool operator==(const Time &) const = default;
};

// Opaque caller-supplied tags echoed back on Info and events.
using Metadata = std::map<std::string, Json>;

struct Info {
  ID id;
  Status status = Status::running;
  std::string command;
  std::string cwd;
  std::string shell;
  // Absolute path of the file capturing combined stdout/stderr.
  std::string file;
  std::optional<int64_t> pid;
  std::optional<double> exit;
  std::optional<std::string> signal;
  Metadata metadata;
  Time time;

  bool operator==(const Info &) const = default;
};

struct CreateInput {
  std::string command;
  std::optional<std::string> cwd;
  std::optional<int64_t> timeout;
  std::optional<Metadata> metadata;

  bool operator==(const CreateInput &) const = default;
};

struct OutputInput {
  // Byte offset to read from. Defaults to 0.
  std::optional<int64_t> cursor;
  // Maximum number of bytes to return. Defaults to 65536.
  std::optional<int64_t> limit;

  bool operator==(const OutputInput &) const = default;
};

struct Output {
  std::string output;
  // Absolute cursor after this page. Equals size once fully caught up.
  int64_t cursor = 0;
  // Total bytes captured so far.
  int64_t size = 0;
  bool truncated = false;

  bool operator==(const Output &) const = default;
};

namespace events {

const event::Definition &Created();
const event::Definition &Exited();
const event::Definition &Deleted();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::shell

namespace lazycode::schema {

template <>
struct Codec<shell::Status> {
  static shell::Status decode(const Json &value);
  static Json encode(shell::Status value);
};

template <>
struct Codec<shell::Info> {
  static shell::Info decode(const Json &value);
  static Json encode(const shell::Info &value);
};

template <>
struct Codec<shell::CreateInput> {
  static shell::CreateInput decode(const Json &value);
  static Json encode(const shell::CreateInput &value);
};

template <>
struct Codec<shell::OutputInput> {
  static shell::OutputInput decode(const Json &value);
  static Json encode(const shell::OutputInput &value);
};

template <>
struct Codec<shell::Output> {
  static shell::Output decode(const Json &value);
  static Json encode(const shell::Output &value);
};

}  // namespace lazycode::schema
