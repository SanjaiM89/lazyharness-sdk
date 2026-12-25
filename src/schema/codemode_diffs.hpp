#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/file_diff.hpp"
#include "schema/tool.hpp"

namespace lazycode::schema::codemode_diffs {

// The most patch text an execute call keeps on its part; changes past it keep
// only their counts.
inline constexpr std::size_t MAX_PATCH_BYTES = 200'000;
// The most changes an execute call lists.
inline constexpr std::size_t MAX_FILES = 50;

using Status = file_diff::Status;

// One change a program made to a file, in the order it made them. Counts are
// absent where they aren't known.
struct File {
  std::string file;
  Status status = Status::modified;
  std::optional<double> additions;
  std::optional<double> deletions;
  std::optional<std::string> patch;

  bool operator==(const File &) const = default;
};

// What a collector holds, saved with a suspended run so its resume goes on
// from the same changes.
struct State {
  std::vector<File> files;
  double budget = static_cast<double>(MAX_PATCH_BYTES);

  bool operator==(const State &) const = default;
};

// The subset of FileAccess.Target used by the change helpers.
struct Target {
  std::string resource;

  bool operator==(const Target &) const = default;
};

// Synchronous collector mirroring the upstream Service implementation.
class Collector {
 public:
  Collector(std::function<void()> changed = {}, std::optional<State> restored = std::nullopt);
  Collector(const Collector &) = default;
  Collector &operator=(const Collector &) = default;
  Collector(Collector &&) = default;
  Collector &operator=(Collector &&) = default;

  // Keeps each change as it arrives, within the budget: past MAX_FILES it is
  // dropped, and past the patch budget it keeps only its counts.
  void record(const File &recorded);
  std::vector<File> files() const;
  State state() const;

  // Mirrors the collector's `changed` Effect signal through a callback.
  std::function<void()> changed;
  void notifyChanged() const;

 private:
  std::vector<File> entries;
  double budget = static_cast<double>(MAX_PATCH_BYTES);
};

Collector make(std::function<void()> changed = {}, std::optional<State> restored = std::nullopt);

// Records a change when a collector is present, then signals `changed`.
void record(Collector *collector, const File &change);

// A change written in full: the diff the write path already built for its
// permission request, or what is known. An overwrite that changed nothing is
// no change.
void written(Collector *collector, const Target &target, Status status,
             const std::optional<file_diff::Info> &preview);

// Text added to the end of a file: its lines are what it adds, counted
// without reading the file.
void appended(Collector *collector, const Target &target, Status status, const std::optional<std::string> &text);

// The changes an inner call made, from its own result. Edit and patch return
// each file's diff in metadata.files. Write returns none, so its change comes
// from what it was asked to write: a created file's lines are its content; an
// overwrite's counts aren't known without reading the file.
std::vector<File> changes(const std::string &tool, const Json &input, const tool::Result &result);

// Runs an inner tool call result through the collector and reports the
// changes it recorded.
tool::Result around(Collector &collector, const std::string &tool, const Json &input, const tool::Result &result);

}  // namespace lazycode::schema::codemode_diffs

namespace lazycode::schema {

template <>
struct Codec<codemode_diffs::File> {
  static codemode_diffs::File decode(const Json &value);
  static Json encode(const codemode_diffs::File &value);
};

template <>
struct Codec<codemode_diffs::State> {
  static codemode_diffs::State decode(const Json &value);
  static Json encode(const codemode_diffs::State &value);
};

}  // namespace lazycode::schema
