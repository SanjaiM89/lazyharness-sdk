#include "schema/environment_local.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "platform/file_ops.hpp"
#include "util/uuid.hpp"

namespace lazycode::schema::environment {

namespace {

using platform::file_ops::DirectoryEntryInfo;
using platform::file_ops::EntryKind;
using platform::file_ops::HostError;
using platform::file_ops::HostFile;
using ResultFileRead = Result<FileRead, FileError>;
using ResultInfo = Result<FileInfo, FileError>;
using ResultList = Result<std::vector<DirEntry>, FileError>;
using ResultString = Result<std::string, FileError>;
using ResultVoid = Result<void, FileError>;
using ResultBytes = Result<std::vector<std::uint8_t>, FileError>;

constexpr double STREAM_CHUNK_BYTES = 64.0 * 1024.0;
constexpr double MAX_SAFE_INTEGER = 9007199254740991.0;

std::string posixDirname(std::string_view path) {
  if (path.empty()) return ".";
  const bool hasRoot = path[0] == '/';
  std::ptrdiff_t end = -1;
  bool matchedSlash = true;
  for (std::ptrdiff_t index = static_cast<std::ptrdiff_t>(path.size()) - 1; index >= 1; --index) {
    if (path[static_cast<std::size_t>(index)] == '/') {
      if (!matchedSlash) {
        end = index;
        break;
      }
    } else {
      matchedSlash = false;
    }
  }
  if (end == -1) return hasRoot ? "/" : ".";
  if (hasRoot && end == 1) return "//";
  return std::string(path.substr(0, static_cast<std::size_t>(end)));
}

std::string posixBasename(std::string_view path) {
  if (path.empty()) return {};
  std::size_t end = path.size();
  while (end > 0 && path[end - 1] == '/') --end;
  if (end == 0) return {};
  std::size_t start = end;
  while (start > 0 && path[start - 1] != '/') --start;
  return std::string(path.substr(start, end - start));
}

std::string joinPath(const std::string &directory, const std::string &name) {
  if (directory.empty()) return name;
  if (name.empty()) return directory;
  std::filesystem::path joined = std::filesystem::path(directory) / name;
  std::string normalized = joined.lexically_normal().string();
  if (normalized.size() > 2 && normalized[0] == '.' && normalized[1] == '/') normalized.erase(0, 2);
  return normalized;
}

FileType fileType(EntryKind kind) {
  switch (kind) {
    case EntryKind::file: return FileType::file;
    case EntryKind::directory: return FileType::directory;
    case EntryKind::symlink: return FileType::symlink;
    case EntryKind::other: return FileType::other;
  }
  return FileType::other;
}

Json causeJson(const HostError &error) {
  Json cause = {{"name", "Error"}, {"message", error.message}};
  if (error.code != 0) {
    const std::string code = platform::file_ops::errnoCode(error.code);
    if (!code.empty()) cause["code"] = code;
    cause["errno"] = error.code;
  }
  return cause;
}

Failed failed(const std::string &path, const HostError &error) {
  return Failed{path, causeJson(error), std::nullopt};
}

bool isMissing(const HostError &error) { return error.code == ENOENT || error.code == ENOTDIR; }

FileError mapError(const std::string &path, const HostError &error, bool missing) {
  if (missing && isMissing(error)) return NotFound{path};
  return failed(path, error);
}

FileError mapStatError(const std::string &path, const platform::file_ops::PathStat &stat) {
  return mapError(path, HostError{stat.errorCode, stat.errorMessage}, true);
}

FileInfo fileInfo(const platform::file_ops::PathStat &stat) {
  return FileInfo{fileType(stat.kind), static_cast<double>(stat.size), static_cast<double>(stat.mtimeMs)};
}

asio::awaitable<ResultInfo> statOn(std::string value, bool follow) {
  const auto status = platform::file_ops::statDetailed(value, follow);
  if (!status.ok) co_return ResultInfo::err(mapStatError(value, status));
  co_return ResultInfo::ok(fileInfo(status));
}

asio::awaitable<ResultFileRead> readOn(std::string value, std::optional<ReadRange> range) {
  if (range && !isValidReadRange(*range)) {
    co_return ResultFileRead::err(
        Failed{value, Json{{"name", "Error"}, {"message", "Invalid read range"}}, std::nullopt});
  }

  auto statResult = co_await statOn(value, true);
  if (!statResult) co_return ResultFileRead::err(std::move(statResult).error());
  const FileInfo info = statResult.value();
  if (info.type != FileType::file) co_return ResultFileRead::err(WrongKind{value, info.type});

  if (!range) {
    std::vector<std::uint8_t> bytes;
    HostError error;
    if (!platform::file_ops::readWhole(value, bytes, error)) {
      co_return ResultFileRead::err(mapError(value, error, true));
    }
    co_return ResultFileRead::ok(FileRead{info, std::move(bytes)});
  }

  // Zero-size entries can be procfs or sysfs pseudo-files whose contents only
  // appear on read.
  const double limit =
      info.size > 0.0 ? std::max(0.0, std::min(range->length, info.size - range->offset))
                      : std::min(range->length, MAX_SAFE_INTEGER - range->offset);
  if (limit == 0.0) co_return ResultFileRead::ok(FileRead{info, {}});

  HostError error;
  HostFile handle = HostFile::openRead(value, error);
  if (!handle.valid()) co_return ResultFileRead::err(mapError(value, error, true));
  std::vector<std::uint8_t> bytes;
  const auto offset = static_cast<std::uint64_t>(range->offset);
  const auto length = static_cast<std::uint64_t>(limit);
  const bool readOk = handle.readRange(offset, length, bytes, error);
  HostError closeError;
  const bool closed = handle.close(closeError);
  if (!readOk) co_return ResultFileRead::err(mapError(value, error, true));
  if (!closed) co_return ResultFileRead::err(mapError(value, closeError, true));
  co_return ResultFileRead::ok(FileRead{info, std::move(bytes)});
}

asio::awaitable<ResultInfo> statFile(const std::string &value) { return statOn(value, false); }

asio::awaitable<ResultList> listOn(std::string value) {
  auto statResult = co_await statOn(value, true);
  if (!statResult) co_return ResultList::err(std::move(statResult).error());
  const FileInfo info = statResult.value();
  if (info.type != FileType::directory) co_return ResultList::err(WrongKind{value, info.type});

  std::vector<DirectoryEntryInfo> entries;
  HostError error;
  if (!platform::file_ops::listDetailed(value, entries, error)) {
    co_return ResultList::err(mapError(value, error, true));
  }
  std::vector<DirEntry> out;
  out.reserve(entries.size());
  for (auto &entry : entries) {
    out.push_back(DirEntry{std::move(entry.name), fileType(entry.kind)});
  }
  co_return ResultList::ok(std::move(out));
}

asio::awaitable<ResultVoid> writeOn(std::string value, std::vector<std::uint8_t> bytes) {
  HostError error;
  if (!platform::file_ops::makeDirectories(posixDirname(value), error)) {
    co_return ResultVoid::err(failed(value, error));
  }
  if (!platform::file_ops::writeWhole(value, bytes, error)) {
    co_return ResultVoid::err(failed(value, error));
  }
  co_return ResultVoid::ok();
}

asio::awaitable<ResultVoid> removeOn(std::string value) {
  HostError error;
  if (!platform::file_ops::removeTree(value, error)) co_return ResultVoid::err(failed(value, error));
  co_return ResultVoid::ok();
}

asio::awaitable<ResultVoid> moveOn(std::string from, std::string to) {
  auto source = co_await statOn(from, false);
  if (!source) co_return ResultVoid::err(std::move(source).error());

  std::string destination = to;
  auto target = co_await statOn(to, false);
  if (target) {
    if (target.value().type == FileType::directory) destination = joinPath(to, posixBasename(from));
  } else if (!std::holds_alternative<NotFound>(target.error())) {
    co_return ResultVoid::err(std::move(target).error());
  }

  HostError error;
  if (!platform::file_ops::renamePath(from, destination, error)) {
    co_return ResultVoid::err(failed(from, error));
  }
  co_return ResultVoid::ok();
}

asio::awaitable<ResultVoid> mkdirOn(std::string value) {
  HostError error;
  if (!platform::file_ops::makeDirectories(value, error)) co_return ResultVoid::err(failed(value, error));
  co_return ResultVoid::ok();
}

asio::awaitable<ResultVoid> appendOn(std::string value, std::vector<std::uint8_t> bytes) {
  HostError error;
  if (!platform::file_ops::appendWhole(value, bytes, error)) co_return ResultVoid::err(failed(value, error));
  co_return ResultVoid::ok();
}

asio::awaitable<ResultString> realpathOn(std::string value) {
  std::string resolved;
  HostError error;
  if (!platform::file_ops::realPath(value, resolved, error)) {
    co_return ResultString::err(mapError(value, error, true));
  }
  co_return ResultString::ok(std::move(resolved));
}

struct StreamState {
  HostFile handle;
  bool opened = false;
};

util::Stream<std::vector<std::uint8_t>, FileError> streamOn(std::string value,
                                                             std::optional<StreamOptions> options) {
  using Out = util::Stream<std::vector<std::uint8_t>, FileError>;
  if (options && options->bytesToRead && *options->bytesToRead <= 0.0) return Out();

  auto state = std::make_shared<StreamState>();
  auto reader = [state, value](double offset, double length) -> asio::awaitable<ResultBytes> {
    if (!state->opened) {
      HostError openError;
      state->handle = HostFile::openRead(value, openError);
      if (!state->handle.valid()) co_return ResultBytes::err(mapError(value, openError, true));
      state->opened = true;
    }
    std::vector<std::uint8_t> bytes;
    HostError error;
    const auto start = static_cast<std::uint64_t>(offset);
    const auto count = static_cast<std::uint64_t>(length);
    if (!state->handle.readRange(start, count, bytes, error)) {
      co_return ResultBytes::err(mapError(value, error, true));
    }
    co_return ResultBytes::ok(std::move(bytes));
  };
  return paginate<FileError>(options, STREAM_CHUNK_BYTES, std::move(reader));
}

asio::awaitable<ResultVoid> writeStreamOn(std::string value,
                                          util::Stream<std::vector<std::uint8_t>, FileError> chunks) {
  const std::string temporary = joinPath(posixDirname(value), ".opencode-copy-" + util::uuid() + ".tmp");
  bool moved = false;

  // Stage replacements privately (0600) so restricted files never briefly
  // widen; new files use the default umask.
  const auto initial = platform::file_ops::statDetailed(value, false);
  const int mode = initial.ok && initial.kind == EntryKind::file ? 0600 : 0666;
  HostError error;
  HostFile staged = HostFile::openExclusive(temporary, mode, error);
  if (!staged.valid()) co_return ResultVoid::err(failed(temporary, error));

  struct Cleanup {
    HostFile *file = nullptr;
    std::string temporary;
    bool *moved = nullptr;
    ~Cleanup() {
      if (file != nullptr) {
        HostError ignored;
        file->close(ignored);
      }
      if (moved != nullptr && !*moved) platform::file_ops::removeForce(temporary);
    }
  } cleanup{&staged, temporary, &moved};

  while (true) {
    auto item = co_await chunks.next();
    if (!item) co_return ResultVoid::err(std::move(item).error());
    if (!item->has_value()) break;
    const auto &bytes = **item;
    if (bytes.empty()) continue;
    HostError writeError;
    if (!staged.writeAll(bytes.data(), bytes.size(), writeError)) {
      co_return ResultVoid::err(failed(temporary, writeError));
    }
  }

  const auto existing = platform::file_ops::statDetailed(value, false);
  if (existing.ok && existing.kind == EntryKind::file) {
    // Permission bits only: a replaced file's setuid, setgid and sticky bits
    // are never carried over.
    HostError chmodError;
    if (!staged.chmod(static_cast<int>(existing.mode & 0777), chmodError)) {
      co_return ResultVoid::err(failed(value, chmodError));
    }
  }

  HostError closeError;
  if (!staged.close(closeError)) co_return ResultVoid::err(failed(value, closeError));
  HostError renameError;
  if (!platform::file_ops::renamePath(temporary, value, renameError)) {
    co_return ResultVoid::err(failed(value, renameError));
  }
  moved = true;
  co_return ResultVoid::ok();
}

Files makeLocalFiles() {
  Files files;
  files.read = [](const std::string &value, std::optional<ReadRange> range) { return readOn(value, range); };
  files.stat = [](const std::string &value) { return statFile(value); };
  files.list = [](const std::string &value) { return listOn(value); };
  files.write = [](const std::string &value, const std::vector<std::uint8_t> &bytes) {
    return writeOn(value, bytes);
  };
  files.remove = [](const std::string &value) { return removeOn(value); };
  files.move = [](const std::string &from, const std::string &to) { return moveOn(from, to); };
  files.mkdir = [](const std::string &value) { return mkdirOn(value); };
  files.append = [](const std::string &value, const std::vector<std::uint8_t> &bytes) {
    return appendOn(value, bytes);
  };
  files.realpath = [](const std::string &value) { return realpathOn(value); };
  files.stream = [](const std::string &value, std::optional<StreamOptions> options) {
    return streamOn(value, options);
  };
  files.writeStream = [](const std::string &value, util::Stream<std::vector<std::uint8_t>, FileError> chunks) {
    return writeStreamOn(value, std::move(chunks));
  };
  return files;
}

}  // namespace

const Files &localFiles() {
  static const Files files = makeLocalFiles();
  return files;
}

LocalDriver makeLocalDriver(std::shared_ptr<platform::Spawner> spawner) {
  return LocalDriver{std::move(spawner), localFiles()};
}

asio::awaitable<void> closeStagedFile(std::function<void()> close, const std::string &temporary, bool moved) {
  try {
    if (close) close();
  } catch (...) {
  }
  if (!moved) platform::file_ops::removeForce(temporary);
  co_return;
}

}  // namespace lazycode::schema::environment
