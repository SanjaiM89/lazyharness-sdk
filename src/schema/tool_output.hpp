#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "schema/state.hpp"
#include "schema/tool.hpp"

namespace lazycode::schema::tool_output {

using Bytes = std::vector<std::uint8_t>;

inline constexpr std::int64_t MAX_LINES = 2'000;
inline constexpr std::int64_t MAX_BYTES = 50 * 1024;  // 50 KiB
// Upstream expresses retention as `Duration.days(7)`; the synchronous adapter
// carries milliseconds so injected clocks and retention use the same unit.
inline constexpr std::int64_t RETENTION = 7LL * 24 * 60 * 60 * 1000;
inline constexpr const char *DIRECTORY = "tool-output";

// "tool_" followed by an unscoped 26-character Identifier.
std::string fileName(std::optional<std::int64_t> timestamp = std::nullopt);

// Text parts joined by a line break; file parts are dropped.
std::string textOf(const std::vector<tool::Content> &content);

// Where a UTF-8 character crossing `cut` starts and ends. `end` is nullopt
// while a running stream ends after a valid, incomplete prefix.
struct Split {
  std::size_t start = 0;
  std::optional<std::size_t> end;

  bool operator==(const Split &) const = default;
};

std::optional<Split> splitCharacter(std::span<const std::uint8_t> bytes, std::int64_t cut, bool running);

std::string formatSize(std::int64_t bytes);

struct Ends {
  Bytes start;
  Bytes end;
  bool endCutsLine = false;
  std::int64_t cut = 0;

  bool operator==(const Ends &) const = default;
};

// The kept start and end of an output too long for the limits, each up to
// half of both. `tailFrom` is the original offset of `tail[0]` inside `size`.
Ends keepEnds(std::span<const std::uint8_t> head, std::span<const std::uint8_t> tail, std::int64_t tailFrom,
              std::int64_t size, std::int64_t maxBytes, std::optional<std::int64_t> maxLines = std::nullopt);

std::string cutNote(const Ends &ends, std::optional<std::int64_t> total, const std::string &saved);

std::int64_t newlinesIn(std::span<const std::uint8_t> bytes);

// A normalized tool result: content is always a list of parts.
struct Result {
  std::optional<Json> output;
  std::vector<tool::Content> content;
  std::optional<tool::Metadata> metadata;

  bool operator==(const Result &) const = default;
};

struct Limits {
  std::int64_t maxLines = MAX_LINES;
  std::int64_t maxBytes = MAX_BYTES;

  bool operator==(const Limits &) const = default;
};

// Partial limits passed to Editor::configure; omitted fields stay unchanged.
struct LimitsUpdate {
  std::optional<std::int64_t> maxLines;
  std::optional<std::int64_t> maxBytes;
};

// The State editor exposed through Service::transform.
class Editor {
 public:
  explicit Editor(Limits &limits) : limits_(&limits) {}

  void configure(const LimitsUpdate &update);

 private:
  Limits *limits_;
};

// Injectable filesystem operations. Upstream FSUtil errors are represented by
// exceptions; the save path catches them and reports their first line.
struct Fs {
  std::function<void(const std::string &)> ensureDir;
  std::function<void(const std::string &, const std::string &)> writeFileString;
  std::function<void(const std::string &, const Bytes &)> writeWithDirs;
  std::function<std::vector<std::string>(const std::string &)> readDirectory;
  // Modification time in epoch milliseconds, or nullopt when unavailable.
  std::function<std::optional<std::int64_t>(const std::string &)> mtimeMillis;
  std::function<void(const std::string &)> remove;
};

struct Hooks {
  Fs fs;
  // Wall clock in epoch milliseconds; used for retention cutoffs.
  std::function<std::int64_t()> now;
  // Receives the file path and failure cause when full output cannot be saved.
  std::function<void(const std::string &file, const std::string &cause)> onWarning;
};

// Portable synchronous adapter for the internal cleanup layer. It performs the
// startup sweep, keeps one hourly timer armed only while retained files exist,
// and coalesces wakes like the capacity-one sliding queue. Runtime scheduling
// and Effect Layer wiring remain outside this helper.
class Sweeper {
 public:
  static constexpr std::int64_t HOUR_MS = 60 * 60 * 1000;

  explicit Sweeper(std::string directory, Fs fs = {}, std::function<std::int64_t()> now = {});

  void start();
  void wake();
  // Advances virtual time while a timer is armed; no-op while waiting for a wake.
  void advance(std::int64_t millis);

  [[nodiscard]] bool waiting() const { return waiting_; }
  [[nodiscard]] bool sleeping() const { return sleeping_; }
  [[nodiscard]] std::int64_t pendingSleeps() const { return sleeping_ ? 1 : 0; }
  [[nodiscard]] std::int64_t totalSleeps() const { return totalSleeps_; }

 private:
  void runSweep();
  void armSleep();

  std::string directory_;
  Fs fs_;
  std::function<std::int64_t()> now_;
  bool started_ = false;
  bool waiting_ = false;
  bool sleeping_ = false;
  bool wakeQueued_ = false;
  std::int64_t sleepRemaining_ = 0;
  std::int64_t totalSleeps_ = 0;
};

// State-backed tool output store rooted at `<dataRoot>/tool-output`.
class Service {
 public:
  explicit Service(std::string dataRoot, Hooks hooks = {});

  state::Registration transform(const std::function<void(Editor &)> &update,
                                state::Registration *out = nullptr);
  void reload();

  // Truncates over-limit output, saving the full text to a retained file when
  // possible. Existing `metadata.truncated` leaves the result untouched.
  Result truncate(const Result &result);

  // Writes bytes the model cannot receive inline to a retained file and
  // returns its path. Filesystem failures propagate like Effect.orDie.
  std::string save(const Bytes &bytes, const std::string &extension);

  // Removes retained tool output files older than RETENTION.
  void cleanup();

  [[nodiscard]] const std::string &directory() const { return directory_; }
  [[nodiscard]] Limits limits() const { return *state_.get(); }
  [[nodiscard]] Sweeper &sweeper() { return sweeper_; }
  [[nodiscard]] const Sweeper &sweeper() const { return sweeper_; }

 private:
  struct Saved {
    std::string file;
    std::optional<std::string> failure;
    std::string message;
  };

  Saved writeFull(const std::string &text);

  std::string directory_;
  Fs fs_;
  std::function<std::int64_t()> now_;
  std::function<void(const std::string &file, const std::string &cause)> onWarning_;
  Sweeper sweeper_;
  state::Interface<Limits, Editor> state_;
};

std::string truncateText(Service &output, const std::string &text);

}  // namespace lazycode::schema::tool_output
