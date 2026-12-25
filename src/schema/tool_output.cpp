#include "schema/tool_output.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#include "schema/identifier.hpp"
#include "util/file_retention.hpp"
#include "util/fs_util.hpp"

namespace lazycode::schema::tool_output {
namespace {

namespace fs = std::filesystem;

std::int64_t systemNowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::string errnoLabel(const std::error_code &error) {
  const int value = error.value();
  if (value == EEXIST) return "EEXIST: file already exists";
  if (value == ENOENT) return "ENOENT: no such file or directory";
  if (value == ENOTDIR) return "ENOTDIR: not a directory";
  if (value == EISDIR) return "EISDIR: illegal operation on a directory";
  if (value == EACCES) return "EACCES: permission denied";
  if (value == EPERM) return "EPERM: operation not permitted";
  if (value == ENOSPC) return "ENOSPC: no space left on device";
  if (value == EROFS) return "EROFS: read-only file system";
  if (value == ENAMETOOLONG) return "ENAMETOOLONG: name too long";
  if (value != 0) return "E" + std::to_string(value) + ": " + error.message();
  return error.message();
}

[[noreturn]] void throwFsError(const std::error_code &error, std::string_view action, const std::string &path) {
  throw std::runtime_error(errnoLabel(error) + ", " + std::string(action) + " '" + path + "'");
}

void defaultEnsureDir(const std::string &path) {
  std::error_code error;
  fs::create_directories(path, error);
  std::error_code statusError;
  if (!error) {
    if (fs::is_directory(path, statusError) && !statusError) return;
    throwFsError(std::make_error_code(std::errc::file_exists), "mkdir", path);
  }
  if (fs::is_directory(path, statusError) && !statusError) return;
  throwFsError(error, "mkdir", path);
}

void defaultWriteFileString(const std::string &path, const std::string &content) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output) throwFsError(std::error_code(errno, std::generic_category()), "open", path);
  output.write(content.data(), static_cast<std::streamsize>(content.size()));
  if (!output) throwFsError(std::error_code(errno, std::generic_category()), "write", path);
}

void defaultWriteWithDirs(const std::string &path, const Bytes &bytes) {
  util::fs_util::writeWithDirs(path, bytes);
}

std::vector<std::string> defaultReadDirectory(const std::string &path) {
  std::error_code error;
  fs::directory_iterator iterator(path, error);
  if (error) throwFsError(error, "scandir", path);
  std::vector<std::string> entries;
  const fs::directory_iterator end;
  while (iterator != end) {
    entries.push_back(iterator->path().filename().string());
    iterator.increment(error);
    if (error) throwFsError(error, "scandir", path);
  }
  return entries;
}

std::optional<std::int64_t> defaultMtimeMillis(const std::string &path) {
  std::error_code error;
  const fs::file_time_type modified = fs::last_write_time(path, error);
  if (error) return std::nullopt;
  const auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
      modified - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
  return std::chrono::duration_cast<std::chrono::milliseconds>(system.time_since_epoch()).count();
}

void defaultRemove(const std::string &path) {
  std::error_code error;
  fs::remove(path, error);
}

Fs resolveFs(Fs input) {
  if (!input.ensureDir) input.ensureDir = defaultEnsureDir;
  if (!input.writeFileString) input.writeFileString = defaultWriteFileString;
  if (!input.writeWithDirs) input.writeWithDirs = defaultWriteWithDirs;
  if (!input.readDirectory) input.readDirectory = defaultReadDirectory;
  if (!input.mtimeMillis) input.mtimeMillis = defaultMtimeMillis;
  if (!input.remove) input.remove = defaultRemove;
  return input;
}

std::function<std::int64_t()> resolveNow(std::function<std::int64_t()> now) {
  if (!now) return systemNowMillis;
  return now;
}

std::string joinPath(const std::string &directory, const std::string &name) {
  return (fs::path(directory) / name).string();
}

bool isContinuation(std::uint8_t byte) { return (byte & 0xc0) == 0x80; }

std::optional<std::uint8_t> byteAt(std::span<const std::uint8_t> bytes, std::int64_t index) {
  if (index < 0 || index >= static_cast<std::int64_t>(bytes.size())) return std::nullopt;
  return bytes[static_cast<std::size_t>(index)];
}

std::int64_t indexOfByte(std::span<const std::uint8_t> bytes, std::uint8_t value, std::int64_t from) {
  const auto length = static_cast<std::int64_t>(bytes.size());
  if (from < 0) from = 0;
  if (from >= length) return -1;
  for (std::int64_t index = from; index < length; ++index) {
    if (bytes[static_cast<std::size_t>(index)] == value) return index;
  }
  return -1;
}

std::int64_t lastIndexOfByte(std::span<const std::uint8_t> bytes, std::uint8_t value, std::int64_t from) {
  const auto length = static_cast<std::int64_t>(bytes.size());
  if (from < 0 || length == 0) return -1;
  if (from >= length) from = length - 1;
  for (std::int64_t index = from; index >= 0; --index) {
    if (bytes[static_cast<std::size_t>(index)] == value) return index;
  }
  return -1;
}

// Node buffer.isUtf8 for a complete sequence of the expected width.
bool validUtf8Sequence(std::span<const std::uint8_t> bytes, std::int64_t start, std::int64_t end) {
  const std::int64_t length = end - start;
  if (length < 2 || length > 4 || start < 0 || end > static_cast<std::int64_t>(bytes.size())) return false;
  const auto at = [bytes, start](std::int64_t offset) {
    return bytes[static_cast<std::size_t>(start + offset)];
  };
  const std::uint8_t lead = at(0);
  if (length == 2) return lead >= 0xc2 && lead <= 0xdf && isContinuation(at(1));
  if (length == 3) {
    if (lead < 0xe0 || lead > 0xef) return false;
    const std::uint8_t second = at(1);
    if (lead == 0xe0 && (second < 0xa0 || second > 0xbf)) return false;
    if (lead == 0xed && (second < 0x80 || second > 0x9f)) return false;
    if (!isContinuation(second) || !isContinuation(at(2))) return false;
    return true;
  }
  if (lead < 0xf0 || lead > 0xf4) return false;
  const std::uint8_t second = at(1);
  if (lead == 0xf0 && (second < 0x90 || second > 0xbf)) return false;
  if (lead == 0xf4 && (second < 0x80 || second > 0x8f)) return false;
  if (!isContinuation(second) || !isContinuation(at(2)) || !isContinuation(at(3))) return false;
  return true;
}

// Whether the available bytes before a live EOF are a valid prefix of the
// expected sequence, which leaves TextDecoder's streaming output empty.
bool validIncompletePrefix(std::span<const std::uint8_t> bytes, std::int64_t start, std::int64_t expectedEnd) {
  const std::int64_t length = static_cast<std::int64_t>(bytes.size());
  if (start < 0 || start >= length || expectedEnd <= length) return false;
  const auto at = [bytes, start](std::int64_t offset) { return bytes[static_cast<std::size_t>(start + offset)]; };
  const std::uint8_t lead = at(0);
  const std::int64_t expectedLength = expectedEnd - start;
  if (expectedLength == 2) {
    if (lead < 0xc2 || lead > 0xdf) return false;
    if (length - start >= 2) return isContinuation(at(1));
    return true;
  }
  if (expectedLength == 3) {
    if (lead < 0xe0 || lead > 0xef) return false;
    if (length - start >= 2) {
      const std::uint8_t second = at(1);
      if (lead == 0xe0 && (second < 0xa0 || second > 0xbf)) return false;
      if (lead == 0xed && (second < 0x80 || second > 0x9f)) return false;
      if (!isContinuation(second)) return false;
    }
    if (length - start >= 3) return isContinuation(at(2));
    return true;
  }
  if (expectedLength == 4) {
    if (lead < 0xf0 || lead > 0xf4) return false;
    if (length - start >= 2) {
      const std::uint8_t second = at(1);
      if (lead == 0xf0 && (second < 0x90 || second > 0xbf)) return false;
      if (lead == 0xf4 && (second < 0x80 || second > 0x8f)) return false;
      if (!isContinuation(second)) return false;
    }
    if (length - start >= 3 && !isContinuation(at(2))) return false;
    if (length - start >= 4) return isContinuation(at(3));
    return true;
  }
  return false;
}

std::int64_t countLines(const std::string &text) {
  if (text.empty()) return 0;
  std::int64_t count = 1;
  for (std::size_t index = text.find('\n'); index != std::string::npos && index < text.size() - 1;
       index = text.find('\n', index + 1)) {
    ++count;
  }
  return count;
}

// Number.prototype.toFixed(1): nearest tenth, ties away from zero on the
// exact binary value of the double.
std::string fixed1(double value) {
  const long double exact = static_cast<long double>(value);
  const long double scaled = exact * 10;
  long long units = static_cast<long long>(std::floor(scaled));
  if (scaled - static_cast<long double>(units) >= 0.5L) ++units;
  return std::to_string(units / 10) + "." + std::to_string(units % 10);
}

std::string bytesToString(std::span<const std::uint8_t> bytes) {
  return std::string(reinterpret_cast<const char *>(bytes.data()), bytes.size());
}

Bytes stringToBytes(std::string_view text) {
  const auto *data = reinterpret_cast<const std::uint8_t *>(text.data());
  return Bytes(data, data + text.size());
}

std::int64_t ceilHalf(std::int64_t value) { return value / 2 + (value > 0 && value % 2 != 0 ? 1 : 0); }

std::int64_t snapStart(std::span<const std::uint8_t> bytes, std::int64_t bound, bool whole, std::int64_t tailStart);

std::int64_t startEnd(std::span<const std::uint8_t> bytes, std::int64_t limit, std::optional<std::int64_t> count,
                      bool whole, std::int64_t tailStart) {
  const std::int64_t bound = std::min(limit, static_cast<std::int64_t>(bytes.size()));
  if (bound <= 0) return 0;
  if (count) {
    std::int64_t end = 0;
    for (std::int64_t line = 0; line < *count; ++line) {
      const std::int64_t next = indexOfByte(bytes, 10, end);
      if (next == -1 || next >= bound) return snapStart(bytes, bound, whole, tailStart);
      end = next + 1;
    }
    return end;
  }
  return snapStart(bytes, bound, whole, tailStart);
}

std::int64_t snapStart(std::span<const std::uint8_t> bytes, std::int64_t bound, bool whole, std::int64_t tailStart) {
  if (whole) return bound;
  const auto atBound = byteAt(bytes, bound);
  if (atBound && *atBound == 10 && bound + 1 < tailStart) return bound + 1;
  const std::int64_t lineEnd = lastIndexOfByte(bytes, 10, bound - 1) + 1;
  if (lineEnd > bound / 2) return lineEnd;
  const auto beforeBound = byteAt(bytes, bound - 1);
  if (beforeBound && *beforeBound == 13 && atBound && *atBound == 10) return bound - 1;
  const auto split = splitCharacter(bytes, bound, false);
  return split ? static_cast<std::int64_t>(split->start) : bound;
}

std::int64_t snapEnd(std::span<const std::uint8_t> bytes, std::int64_t minFrom) {
  const auto length = static_cast<std::int64_t>(bytes.size());
  if (minFrom == 0 || (minFrom > 0 && bytes[static_cast<std::size_t>(minFrom - 1)] == 10)) return minFrom;
  const std::int64_t lineStart = indexOfByte(bytes, 10, minFrom) + 1;
  if (lineStart > 0 && lineStart < length &&
      static_cast<double>(lineStart - minFrom) < static_cast<double>(length - minFrom) / 2.0) {
    return lineStart;
  }
  const auto split = splitCharacter(bytes, minFrom, false);
  return split && split->end ? static_cast<std::int64_t>(*split->end) : minFrom;
}

std::int64_t endStart(std::span<const std::uint8_t> bytes, std::int64_t from, std::optional<std::int64_t> count) {
  const auto length = static_cast<std::int64_t>(bytes.size());
  const std::int64_t minFrom = std::min(std::max<std::int64_t>(0, from), length);
  if ((count && *count == 0) || minFrom >= length) return length;
  if (count) {
    std::int64_t start = length - (!bytes.empty() && bytes.back() == 10 ? 1 : 0);
    for (std::int64_t line = 0; line < *count; ++line) {
      const std::int64_t previous = start > 0 ? lastIndexOfByte(bytes, 10, start - 1) : -1;
      if (previous < minFrom - 1) return snapEnd(bytes, minFrom);
      start = previous;
    }
    return start + 1;
  }
  return snapEnd(bytes, minFrom);
}

bool toolOutputEntry(const std::string &name) {
  if (name.size() < 17) return false;
  if (name.compare(0, 5, "tool_") != 0) return false;
  for (std::size_t index = 5; index < 17; ++index) {
    const char character = name[index];
    if (!((character >= '0' && character <= '9') || (character >= 'a' && character <= 'f'))) return false;
  }
  return true;
}

std::vector<std::string> listToolOutputs(const Fs &fs, const std::string &directory) {
  std::vector<std::string> entries;
  try {
    for (const std::string &entry : fs.readDirectory(directory)) {
      if (toolOutputEntry(entry)) entries.push_back(entry);
    }
  } catch (...) {
    return {};
  }
  return entries;
}

std::int64_t cleanupToolOutputs(const Fs &fs, const std::string &directory, std::int64_t retentionMillis,
                                std::int64_t nowMillis) {
  const std::vector<std::string> entries = listToolOutputs(fs, directory);
  if (entries.empty()) return 0;
  std::vector<std::string> paths;
  paths.reserve(entries.size());
  for (const std::string &entry : entries) paths.push_back(joinPath(directory, entry));
  util::file_retention::cleanup(
      util::file_retention::Fs{
          .mtimeMillis = [&fs](const std::string &file) { return fs.mtimeMillis(file); },
          .remove = [&fs](const std::string &file) { fs.remove(file); },
      },
      paths, static_cast<double>(retentionMillis), nowMillis);
  return static_cast<std::int64_t>(listToolOutputs(fs, directory).size());
}

state::Interface<Limits, Editor>::Options stateOptions() {
  state::Interface<Limits, Editor>::Options options;
  options.name = "tool-output";
  options.initial = [] { return Limits{}; };
  options.editor = [](Limits &limits) { return Editor(limits); };
  return options;
}

std::string stripTrailingLineBreak(std::string value) {
  if (value.size() >= 2 && value[value.size() - 2] == '\r' && value.back() == '\n') {
    value.resize(value.size() - 2);
  } else if (!value.empty() && value.back() == '\n') {
    value.pop_back();
  }
  return value;
}

std::string firstLine(const std::string &message) {
  const std::size_t newline = message.find('\n');
  return newline == std::string::npos ? message : message.substr(0, newline);
}

}  // namespace

std::string fileName(std::optional<std::int64_t> timestamp) {
  return "tool_" + identifier::create(false, timestamp.value_or(-1));
}

std::string textOf(const std::vector<tool::Content> &content) {
  std::string out;
  bool first = true;
  for (const tool::Content &item : content) {
    if (const auto *text = std::get_if<tool::TextContent>(&item)) {
      if (!first) out += '\n';
      out += text->text;
      first = false;
    }
  }
  return out;
}

std::optional<Split> splitCharacter(std::span<const std::uint8_t> bytes, std::int64_t cut, bool running) {
  const auto length = static_cast<std::int64_t>(bytes.size());
  for (std::int64_t start = cut - 1; start >= std::max<std::int64_t>(0, cut - 3); --start) {
    if (start < 0 || start >= length) return std::nullopt;
    const std::uint8_t lead = bytes[static_cast<std::size_t>(start)];
    if ((lead & 0xc0) == 0x80) continue;
    if (lead < 0xc2 || lead > 0xf4) return std::nullopt;
    const std::int64_t end = start + (lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4);
    if (end <= cut) return std::nullopt;
    if (end <= length) {
      if (!validUtf8Sequence(bytes, start, end)) return std::nullopt;
      return Split{static_cast<std::size_t>(start), static_cast<std::size_t>(end)};
    }
    if (running && validIncompletePrefix(bytes, start, end)) {
      return Split{static_cast<std::size_t>(start), std::nullopt};
    }
    return std::nullopt;
  }
  return std::nullopt;
}

std::string formatSize(std::int64_t bytes) {
  const double kb = static_cast<double>(bytes) / 1024.0;
  if (kb < 1) return bytes == 1 ? "1 byte" : std::to_string(bytes) + " bytes";
  if (kb > 1024) return fixed1(kb / 1024.0) + " MB";
  return std::to_string(static_cast<std::int64_t>(std::floor(kb + 0.5))) + " KB";
}

Ends keepEnds(std::span<const std::uint8_t> head, std::span<const std::uint8_t> tail, std::int64_t tailFrom,
              std::int64_t size, std::int64_t maxBytes, std::optional<std::int64_t> maxLines) {
  const std::int64_t headSize = std::min(size, ceilHalf(maxBytes));
  const std::int64_t tailStart = std::max<std::int64_t>(0, size - maxBytes / 2);
  const std::int64_t startLength =
      startEnd(head, headSize, maxLines ? std::optional<std::int64_t>(ceilHalf(*maxLines)) : std::nullopt,
               headSize == size, tailStart);
  const std::int64_t from =
      endStart(tail, tailStart - tailFrom, maxLines ? std::optional<std::int64_t>(*maxLines / 2) : std::nullopt);

  const auto clampedStart = static_cast<std::size_t>(
      std::min<std::int64_t>(std::max<std::int64_t>(0, startLength), static_cast<std::int64_t>(head.size())));
  const auto clampedFrom = static_cast<std::size_t>(
      std::min<std::int64_t>(std::max<std::int64_t>(0, from), static_cast<std::int64_t>(tail.size())));
  Ends ends;
  ends.start.assign(head.begin(), head.begin() + static_cast<std::ptrdiff_t>(clampedStart));
  ends.end.assign(tail.begin() + static_cast<std::ptrdiff_t>(clampedFrom), tail.end());
  ends.endCutsLine = !ends.end.empty() && tailFrom + from > 0 &&
                     (clampedFrom == 0 || tail[clampedFrom - 1] != 10);
  ends.cut = std::max<std::int64_t>(
      0, size - static_cast<std::int64_t>(ends.start.size()) - static_cast<std::int64_t>(ends.end.size()));
  return ends;
}

std::string cutNote(const Ends &ends, std::optional<std::int64_t> total, const std::string &saved) {
  const std::string size = formatSize(ends.cut);
  if (!total) return "[" + size + " cut; " + saved + "]";
  const std::int64_t first = newlinesIn(ends.start) + 1;
  const std::int64_t endLines =
      newlinesIn(ends.end) + (!ends.end.empty() && ends.end.back() != 10 ? 1 : 0);
  const std::int64_t last = *total - endLines + (ends.endCutsLine ? 1 : 0);
  const bool partly = (!ends.start.empty() && ends.start.back() != 10) || ends.endCutsLine;
  const std::string range = first == last ? "line " + std::to_string(first)
                                          : "lines " + std::to_string(first) + "-" + std::to_string(last);
  return "[" + std::string(partly ? "part of " : "") + range + " of " + std::to_string(*total) + " cut (" + size +
         "); " + saved + "]";
}

std::int64_t newlinesIn(std::span<const std::uint8_t> bytes) {
  std::int64_t count = 0;
  for (const std::uint8_t byte : bytes) {
    if (byte == 10) ++count;
  }
  return count;
}

void Editor::configure(const LimitsUpdate &update) {
  if (update.maxLines) limits_->maxLines = *update.maxLines;
  if (update.maxBytes) limits_->maxBytes = *update.maxBytes;
}

Sweeper::Sweeper(std::string directory, Fs fs, std::function<std::int64_t()> now)
    : directory_(std::move(directory)), fs_(resolveFs(std::move(fs))), now_(resolveNow(std::move(now))) {}

void Sweeper::start() {
  if (started_) return;
  started_ = true;
  runSweep();
}

void Sweeper::runSweep() {
  wakeQueued_ = false;
  const std::int64_t remaining = cleanupToolOutputs(fs_, directory_, RETENTION, now_());
  if (remaining == 0) {
    waiting_ = true;
    sleeping_ = false;
    sleepRemaining_ = 0;
    return;
  }
  waiting_ = false;
  armSleep();
}

void Sweeper::armSleep() {
  sleeping_ = true;
  sleepRemaining_ = HOUR_MS;
  ++totalSleeps_;
}

void Sweeper::wake() {
  if (!started_) {
    wakeQueued_ = true;
    return;
  }
  if (waiting_) {
    waiting_ = false;
    armSleep();
    return;
  }
  wakeQueued_ = true;
}

void Sweeper::advance(std::int64_t millis) {
  if (millis <= 0 || !started_) return;
  if (!sleeping_) return;
  std::int64_t remainingTime = millis;
  while (sleeping_ && remainingTime >= sleepRemaining_) {
    remainingTime -= sleepRemaining_;
    sleeping_ = false;
    sleepRemaining_ = 0;
    wakeQueued_ = false;
    const std::int64_t remaining = cleanupToolOutputs(fs_, directory_, RETENTION, now_());
    if (remaining == 0) {
      waiting_ = true;
      break;
    }
    waiting_ = false;
    armSleep();
  }
  if (sleeping_ && remainingTime > 0) sleepRemaining_ -= remainingTime;
}

Service::Service(std::string dataRoot, Hooks hooks)
    : directory_(joinPath(dataRoot, DIRECTORY)),
      fs_(resolveFs(std::move(hooks.fs))),
      now_(resolveNow(std::move(hooks.now))),
      onWarning_(std::move(hooks.onWarning)),
      sweeper_(directory_, fs_, now_),
      state_(state::create<Limits, Editor>(stateOptions())) {
  sweeper_.start();
}

state::Registration Service::transform(const std::function<void(Editor &)> &update, state::Registration *out) {
  return state_.transform(update, out);
}

void Service::reload() { state_.reload(); }

Service::Saved Service::writeFull(const std::string &text) {
  const std::string file = joinPath(directory_, fileName());
  std::optional<std::string> failure;
  try {
    fs_.ensureDir(directory_);
    fs_.writeFileString(file, text);
    sweeper_.wake();
  } catch (const std::exception &error) {
    const std::string cause = error.what();
    if (onWarning_) onWarning_(file, cause);
    failure = firstLine(cause);
  } catch (...) {
    const std::string cause = "unknown filesystem error";
    if (onWarning_) onWarning_(file, cause);
    failure = cause;
  }
  const std::string message =
      failure ? "full output could not be saved: " + *failure : "full output saved to " + file;
  return Saved{file, std::move(failure), message};
}

Result Service::truncate(const Result &result) {
  if (result.metadata && result.metadata->find("truncated") != result.metadata->end()) return result;

  std::string text;
  for (const tool::Content &item : result.content) {
    if (const auto *part = std::get_if<tool::TextContent>(&item)) {
      if (text.empty() || text.ends_with('\n')) {
        text += part->text;
      } else {
        text += '\n';
        text += part->text;
      }
    }
  }

  const Limits current = *state_.get();
  const std::int64_t totalLines = countLines(text);
  if (totalLines <= current.maxLines && static_cast<std::int64_t>(text.size()) <= current.maxBytes) {
    Result fitted = result;
    tool::Metadata metadata = result.metadata.value_or(tool::Metadata{});
    metadata["truncated"] = false;
    fitted.metadata = std::move(metadata);
    return fitted;
  }

  const Saved saved = writeFull(text);
  const Bytes bytes = stringToBytes(text);
  const Ends ends = keepEnds(bytes, bytes, 0, static_cast<std::int64_t>(bytes.size()), current.maxBytes,
                             current.maxLines);

  std::vector<std::string> parts;
  parts.push_back(bytesToString(ends.start));
  parts.push_back(cutNote(ends, totalLines, saved.message));
  parts.push_back(bytesToString(ends.end));
  std::string shown;
  bool firstPart = true;
  for (std::string &part : parts) {
    if (part.empty()) continue;
    part = stripTrailingLineBreak(std::move(part));
    if (!firstPart) shown += "\n\n";
    shown += part;
    firstPart = false;
  }

  Result truncated = result;
  std::size_t firstText = truncated.content.size();
  for (std::size_t index = 0; index < truncated.content.size(); ++index) {
    if (std::holds_alternative<tool::TextContent>(truncated.content[index])) {
      firstText = index;
      break;
    }
  }
  if (firstText == truncated.content.size()) {
    truncated.content.push_back(tool::TextContent{shown});
  } else {
    std::vector<tool::Content> content;
    content.reserve(truncated.content.size());
    for (std::size_t index = 0; index < truncated.content.size(); ++index) {
      if (!std::holds_alternative<tool::TextContent>(truncated.content[index])) {
        content.push_back(truncated.content[index]);
      } else if (index == firstText) {
        content.push_back(tool::TextContent{shown});
      }
    }
    truncated.content = std::move(content);
  }

  tool::Metadata metadata = result.metadata.value_or(tool::Metadata{});
  metadata["truncated"] = true;
  if (!saved.failure) metadata["outputPath"] = saved.file;
  truncated.metadata = std::move(metadata);
  return truncated;
}

std::string Service::save(const Bytes &bytes, const std::string &extension) {
  const std::string file = joinPath(directory_, fileName() + extension);
  fs_.writeWithDirs(file, bytes);
  sweeper_.wake();
  return file;
}

void Service::cleanup() { (void)cleanupToolOutputs(fs_, directory_, RETENTION, now_()); }

std::string truncateText(Service &output, const std::string &text) {
  Result result;
  result.content.push_back(tool::TextContent{text});
  const Result bounded = output.truncate(result);
  return textOf(bounded.content);
}

}  // namespace lazycode::schema::tool_output
