#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::schema::codemode_snapshots {

// What a suspended run saves beside its program: its run state format, its
// run and session, and its call rows.
struct Header {
  // The run state format, which a resume must match. Builds before it saved
  // their OpenCode version here instead.
  std::string fingerprint;
  std::string runID;
  std::string sessionID;
  // Opaque run state: step rows, the call.key -> row map and diff baselines.
  Json state;
  // Whether `bytes` holds a suspended REPL session snapshot.
  std::optional<bool> repl;

  bool operator==(const Header &) const = default;
};

struct Saved {
  Header header;
  std::vector<uint8_t> bytes;

  bool operator==(const Saved &) const = default;
};

// The serialized shape of a thrown defect: Schema.Defect({includeStack:true}).
struct Defect {
  std::string name;
  std::string message;
  std::optional<std::string> stack;

  bool operator==(const Defect &) const = default;
};

struct TooLargeError {
  static constexpr std::string_view type = "CodeModeSnapshots.TooLargeError";

  double size = 0;
  double max = 0;

  std::string message() const;

  bool operator==(const TooLargeError &) const = default;
};

struct WriteError {
  static constexpr std::string_view type = "CodeModeSnapshots.WriteError";

  std::string runID;
  Defect cause;

  std::string message() const;

  bool operator==(const WriteError &) const = default;
};

using WriteFailure = std::variant<TooLargeError, WriteError>;
using WriteResult = Result<void, WriteFailure>;

struct SweepOptions {
  // Evaluated once, and only when the sweep has a file it might delete.
  std::function<std::set<std::string>()> keep;
  // Snapshots last modified longer ago than this are deleted. Defaults to seven days.
  std::optional<double> maxAge;
};

struct Interface {
  // A failed write leaves no snapshot behind.
  std::function<WriteResult(const std::string &, const Header &, const std::vector<uint8_t> &)> write;
  // A missing or unreadable snapshot is none; a damaged one is deleted before returning none.
  std::function<std::optional<Saved>(const std::string &)> read;
  std::function<void(const std::string &)> remove;
  // Deletes snapshots `keep` rejects and snapshots older than `maxAge`.
  std::function<void(const SweepOptions &)> sweep;
};

// A store that lives as long as this process, for tests.
Interface memory();

}  // namespace lazycode::schema::codemode_snapshots

namespace lazycode::schema {

template <>
struct Codec<codemode_snapshots::Header> {
  static codemode_snapshots::Header decode(const Json &value);
  static Json encode(const codemode_snapshots::Header &value);
};

template <>
struct Codec<codemode_snapshots::Defect> {
  static codemode_snapshots::Defect decode(const Json &value);
  static Json encode(const codemode_snapshots::Defect &value);
};

template <>
struct Codec<codemode_snapshots::TooLargeError> {
  static codemode_snapshots::TooLargeError decode(const Json &value);
  static Json encode(const codemode_snapshots::TooLargeError &value);
};

template <>
struct Codec<codemode_snapshots::WriteError> {
  static codemode_snapshots::WriteError decode(const Json &value);
  static Json encode(const codemode_snapshots::WriteError &value);
};

}  // namespace lazycode::schema
