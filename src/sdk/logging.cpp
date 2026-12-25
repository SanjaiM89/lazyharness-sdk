#include "sdk/logging.hpp"

#include <algorithm>
#include <cctype>
#include <utility>
#include <vector>

namespace lazycode::sdk::logging {
namespace {

std::string lower(std::string_view value) {
  std::string out;
  out.reserve(value.size());
  for (unsigned char ch : value) out.push_back(static_cast<char>(std::tolower(ch)));
  return out;
}

std::string formatMessage(const Json &message) {
  if (message.is_string()) return message.get<std::string>();
  return message.dump();
}

}  // namespace

std::string_view toString(LogLevel level) {
  switch (level) {
    case LogLevel::trace: return "trace";
    case LogLevel::debug: return "debug";
    case LogLevel::info: return "info";
    case LogLevel::warn: return "warn";
    case LogLevel::error: return "error";
    case LogLevel::fatal: return "fatal";
  }
  return "info";
}

std::optional<LogLevel> parseLevel(std::string_view value) {
  const std::string normalized = lower(value);
  if (normalized == "trace") return LogLevel::trace;
  if (normalized == "debug") return LogLevel::debug;
  if (normalized == "info") return LogLevel::info;
  if (normalized == "warn") return LogLevel::warn;
  if (normalized == "error") return LogLevel::error;
  if (normalized == "fatal") return LogLevel::fatal;
  return std::nullopt;
}

std::optional<LogEntry> makeEntry(const StructuredLog &log) {
  const std::optional<LogLevel> level = parseLevel(log.level);
  if (!level) return std::nullopt;

  std::vector<Json> values;
  if (log.message.is_array()) {
    for (const auto &item : log.message) values.push_back(item);
  } else {
    values.push_back(log.message);
  }
  const Json primary = values.empty() ? Json() : values.front();
  std::vector<Json> data;
  if (values.size() > 1) data.assign(values.begin() + 1, values.end());

  std::optional<Json> details;
  if (data.size() == 1 && data[0].is_object()) details = data[0];

  std::optional<Json> detailCause;
  Json detailAttributes = Json::object();
  if (details) {
    for (const auto &[key, value] : details->items()) {
      if (key == "cause") {
        detailCause = value;
      } else {
        detailAttributes[key] = value;
      }
    }
  }

  Json attributes = Json::object();
  if (log.annotations.is_object()) {
    for (const auto &[key, value] : log.annotations.items()) attributes[key] = value;
  }
  for (const auto &[key, value] : detailAttributes.items()) attributes[key] = value;
  if (log.spans.is_object() && !log.spans.empty()) attributes["spans"] = log.spans;
  if (!details && !data.empty()) {
    attributes["data"] = data.size() == 1 ? data[0] : Json(data);
  }

  LogEntry entry;
  entry.level = *level;
  entry.message = formatMessage(primary);
  if (!attributes.empty()) entry.attributes = std::move(attributes);
  if (log.cause) {
    entry.cause = *log.cause;
  } else if (detailCause) {
    entry.cause = *detailCause;
  }
  return entry;
}

void Layer::handle(const StructuredLog &input) const {
  if (!log || !log->emit) return;
  const std::optional<LogEntry> entry = makeEntry(input);
  if (!entry) return;
  try {
    log->emit(*entry);
  } catch (...) {
    // A host logger must not break OpenCode operations.
  }
}

Layer layer(std::optional<LogOptions> log) {
  Layer out;
  out.minimumLevel = log && log->level ? *log->level : LogLevel::info;
  out.log = std::move(log);
  return out;
}

}  // namespace lazycode::sdk::logging
