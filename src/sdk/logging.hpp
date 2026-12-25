#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::sdk::logging {

using Json = schema::Json;

enum class LogLevel { trace, debug, info, warn, error, fatal };

std::string_view toString(LogLevel level);
std::optional<LogLevel> parseLevel(std::string_view value);

// The record shape Effect's structured logger hands to a Logger.make sink.
struct StructuredLog {
  // Effect log levels: "Trace", "Debug", "Info", "Warn", "Error", "Fatal".
  std::string level;
  // Logger.formatStructured puts the log arguments in an array: the primary
  // message followed by data objects.
  Json message = Json::array();
  Json annotations = Json::object();
  Json spans = Json::object();
  std::optional<Json> cause;
};

struct LogEntry {
  LogLevel level = LogLevel::info;
  std::string message;
  std::optional<Json> attributes;
  std::optional<Json> cause;
};

using LogWriter = std::function<void(const LogEntry &)>;

struct LogOptions {
  std::optional<LogLevel> level;
  LogWriter emit;
};

// Converts one structured entry, or nullopt when the level is not a known SDK
// level.
std::optional<LogEntry> makeEntry(const StructuredLog &log);

// Provides the logger and minimum log level of the SDK layer. A host logger
// must not break OpenCode operations, so writer exceptions are swallowed.
struct Layer {
  LogLevel minimumLevel = LogLevel::info;
  std::optional<LogOptions> log;

  void handle(const StructuredLog &entry) const;
};

Layer layer(std::optional<LogOptions> log = std::nullopt);

}  // namespace lazycode::sdk::logging
