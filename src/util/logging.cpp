#include "util/logging.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "util/global.hpp"
#include "util/run_id.hpp"

namespace lazycode::util::logging {
namespace {

namespace fs = std::filesystem;

constexpr size_t LOG_TRIM_CHUNK = 64 * 1024;

std::string nowIso() {
  const auto now = std::chrono::system_clock::now();
  const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
  const auto millis =
      std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
  std::tm utc{};
  gmtime_r(&seconds, &utc);
  char date[32];
  std::strftime(date, sizeof date, "%Y-%m-%dT%H:%M:%S", &utc);
  char full[48];
  std::snprintf(full, sizeof full, "%s.%03dZ", date, static_cast<int>(millis));
  return full;
}

bool plain(const Json &value) { return value.is_object(); }

using Fields = std::vector<std::pair<std::string, Json>>;

void flatten(const Json &input, const std::string &prefix, Fields &out) {
  if (!input.is_object()) {
    out.emplace_back(prefix, input);
    return;
  }
  if (input.empty() && !prefix.empty()) {
    out.emplace_back(prefix, input);
    return;
  }
  for (auto entry = input.begin(); entry != input.end(); ++entry) {
    const std::string path = prefix.empty() ? entry.key() : prefix + "." + entry.key();
    if (plain(entry.value())) {
      flatten(entry.value(), path, out);
    } else {
      out.emplace_back(path, entry.value());
    }
  }
}

// Bare values when they cannot be confused with the key=value framing,
// otherwise the JSON string form.
std::string formatValue(const Json &value) {
  const std::string text = value.is_string() ? value.get<std::string>() : value.dump();
  const bool safe = !text.empty() && std::none_of(text.begin(), text.end(), [](unsigned char character) {
    return std::isspace(character) || character == '=' || character == '"' || character == '\\';
  });
  return safe ? text : Json(text).dump();
}

std::string joinFields(const Fields &fields) {
  std::string line;
  for (const auto &[key, value] : fields) {
    if (!line.empty()) line += ' ';
    line += key + "=" + formatValue(value);
  }
  return line;
}

void breakStaleLock(const std::string &lock) {
  std::error_code error;
  const auto modified = fs::last_write_time(lock, error);
  if (error) return;
  const auto age = fs::file_time_type::clock::now() - modified;
  if (std::chrono::duration_cast<std::chrono::milliseconds>(age).count() < LOG_TRIM_LOCK_STALE_MS) return;
  fs::remove_all(lock, error);
}

struct LockGuard {
  explicit LockGuard(std::string lockPath) : path(std::move(lockPath)) {}
  ~LockGuard() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
  LockGuard(const LockGuard &) = delete;
  LockGuard &operator=(const LockGuard &) = delete;

  std::string path;
};

// First byte after the first newline at or beyond `from`, or EOF when the
// tail has no newline.
size_t lineStart(int fd, size_t from) {
  std::vector<char> chunk(LOG_TRIM_CHUNK);
  size_t cursor = from;
  while (true) {
    const ssize_t count = ::pread(fd, chunk.data(), chunk.size(), static_cast<off_t>(cursor));
    if (count <= 0) return cursor;
    const auto newline = std::find(chunk.begin(), chunk.begin() + count, '\n');
    if (newline != chunk.begin() + count) {
      return cursor + static_cast<size_t>(newline - chunk.begin()) + 1;
    }
    cursor += static_cast<size_t>(count);
  }
}

struct FileWriter {
  explicit FileWriter(const std::string &target) {
    fd = ::open(target.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
  }
  ~FileWriter() {
    if (fd >= 0) ::close(fd);
  }
  FileWriter(const FileWriter &) = delete;
  FileWriter &operator=(const FileWriter &) = delete;

  std::mutex mutex;
  int fd = -1;
};

}  // namespace

std::string format(const Record &record, const std::string &runId) {
  Fields fields;
  fields.emplace_back("timestamp", record.timestamp.empty() ? Json(nowIso()) : Json(record.timestamp));
  fields.emplace_back("level", record.level);
  fields.emplace_back("run", runId);

  const Json message = record.message;
  std::vector<Json> messages;
  if (message.is_array()) {
    for (const Json &value : message) messages.push_back(value);
  } else {
    messages.push_back(message);
  }
  for (const Json &value : messages) {
    if (plain(value)) {
      flatten(value, "", fields);
    } else {
      fields.emplace_back("message", value);
    }
  }
  if (record.cause) fields.emplace_back("cause", *record.cause);
  flatten(record.spans, "", fields);
  flatten(record.annotations, "", fields);
  return joinFields(fields);
}

std::string file(bool local, const std::string &channel) {
  const fs::path directory = globalPaths().log;
  if (!local) return (directory / "opencode.log").string();
  std::string name = "opencode-";
  for (const char character : channel) {
    const bool safe = std::isalnum(static_cast<unsigned char>(character)) || character == '.' ||
                      character == '_' || character == '-';
    name += safe ? character : '-';
  }
  name += ".log";
  return (directory / name).string();
}

Sink fileLogger(const std::string &target, const std::string &runId) {
  std::error_code ignored;
  fs::create_directories(fs::path(target).parent_path(), ignored);
  auto writer = std::make_shared<FileWriter>(target);
  trim(target);
  return [writer, runId](const Record &record) {
    const std::lock_guard lock(writer->mutex);
    if (writer->fd < 0) return;
    // One append write keeps concurrent runs' lines from interleaving.
    const std::string line = format(record, runId) + "\n";
    size_t offset = 0;
    while (offset < line.size()) {
      const ssize_t count = ::write(writer->fd, line.data() + offset, line.size() - offset);
      if (count <= 0) break;
      offset += static_cast<size_t>(count);
    }
  };
}

Sink stderrLogger(const std::string &runId) {
  return [runId](const Record &record) {
    const char *print = std::getenv("OPENCODE_PRINT_LOGS");
    if (print == nullptr || std::string(print) != "1") return;
    std::cerr << format(record, runId) << '\n';
  };
}

std::vector<Sink> loggers(bool local, const std::string &channel, const std::string &runId) {
  const std::string id = runId.empty() ? runID() : runId;
  return {fileLogger(file(local, channel), id), stderrLogger(id)};
}

void trim(const std::string &target, std::optional<size_t> max, std::optional<size_t> keep) {
  const size_t limit = max.value_or(LOG_MAX_BYTES);
  const size_t retained = keep.value_or(LOG_KEEP_BYTES);

  // Every process runs this against the same file; mkdir is the atomic lock.
  // A lock left by a dead process is broken, but this round still skips.
  const std::string lock = target + ".trim";
  std::error_code error;
  if (!fs::create_directory(lock, error)) {
    breakStaleLock(lock);
    return;
  }
  const LockGuard guard(lock);

  const uintmax_t size = fs::file_size(target, error);
  if (error || size <= limit) return;
  const size_t from = size > retained ? static_cast<size_t>(size) - retained : 0;

  const int readFd = ::open(target.c_str(), O_RDONLY | O_CLOEXEC);
  if (readFd < 0) return;
  const int writeFd = ::open(target.c_str(), O_WRONLY | O_CLOEXEC);
  if (writeFd < 0) {
    ::close(readFd);
    return;
  }

  const size_t start = lineStart(readFd, from);
  std::vector<char> chunk(LOG_TRIM_CHUNK);
  size_t readOffset = start;
  size_t writeOffset = 0;
  bool failed = false;
  while (true) {
    const ssize_t count = ::pread(readFd, chunk.data(), chunk.size(), static_cast<off_t>(readOffset));
    if (count <= 0) break;
    size_t written = 0;
    while (written < static_cast<size_t>(count)) {
      const ssize_t part = ::pwrite(writeFd, chunk.data() + written, static_cast<size_t>(count) - written,
                                   static_cast<off_t>(writeOffset + written));
      if (part <= 0) {
        failed = true;
        break;
      }
      written += static_cast<size_t>(part);
    }
    if (failed) break;
    readOffset += static_cast<size_t>(count);
    writeOffset += static_cast<size_t>(count);
  }
  if (!failed) ::ftruncate(writeFd, static_cast<off_t>(writeOffset));
  ::close(readFd);
  ::close(writeFd);
}

std::string minimumLogLevel() {
  const char *value = std::getenv("OPENCODE_LOG_LEVEL");
  std::string level = value ? value : "";
  std::transform(level.begin(), level.end(), level.begin(),
                 [](unsigned char character) { return static_cast<char>(std::toupper(character)); });
  if (level == "DEBUG" || level == "INFO" || level == "WARN" || level == "ERROR") return level;
  return "INFO";
}

}  // namespace lazycode::util::logging
