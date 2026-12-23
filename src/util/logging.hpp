#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::util::logging {

using Json = schema::Json;

// One log file is shared by every process on the machine and only ever
// appended to, so it is bounded by compacting in place instead of rotating.
inline constexpr size_t LOG_MAX_BYTES = 50 * 1024 * 1024;
inline constexpr size_t LOG_KEEP_BYTES = 25 * 1024 * 1024;
inline constexpr std::chrono::milliseconds LOG_TRIM_INTERVAL{60 * 60 * 1000};
// A trim of a 1 GB log takes well under a second, so an older lock belongs to
// a dead process.
inline constexpr double LOG_TRIM_LOCK_STALE_MS = 5 * 60 * 1000;

// A structured log entry, before formatting.
struct Record {
  std::string timestamp;  // ISO-8601; empty means now
  std::string level = "INFO";
  Json message = "";  // a string or a plain object
  std::optional<Json> cause;
  Json spans = Json::object();
  Json annotations = Json::object();
};

// "timestamp=... level=... run=... key=value ..." for one record.
std::string format(const Record &record, const std::string &runId);

// Receives every record a logger is asked to write.
using Sink = std::function<void(const Record &)>;

// The log file for a channel; `local` selects the per-channel name.
std::string file(bool local = true, const std::string &channel = "local");

// Appends formatted records to `target`, creating its directory first.
Sink fileLogger(const std::string &target, const std::string &runId);

// Writes to stderr when OPENCODE_PRINT_LOGS=1.
Sink stderrLogger(const std::string &runId);

// The standard sinks: the file logger plus the stderr logger.
std::vector<Sink> loggers(bool local = true, const std::string &channel = "local",
                          const std::string &runId = "");

// Compacts `target` in place once it exceeds `max`, leaving roughly `keep`
// bytes from a line boundary. Appenders keep their file open with O_APPEND, so
// the file is truncated rather than renamed over.
void trim(const std::string &target, std::optional<size_t> max = std::nullopt,
          std::optional<size_t> keep = std::nullopt);

// OPENCODE_LOG_LEVEL (DEBUG/INFO/WARN/ERROR), INFO by default.
std::string minimumLogLevel();

}  // namespace lazycode::util::logging
