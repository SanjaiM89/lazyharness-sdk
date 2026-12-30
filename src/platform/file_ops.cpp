#include "platform/file_ops.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <limits>
#include <system_error>

namespace lazycode::platform::file_ops {
namespace fs = std::filesystem;

namespace {

void setError(HostError &error, int code, const std::string &message = {}) {
  error.code = code;
  error.message = message.empty() && code != 0 ? std::strerror(code) : message;
}

EntryKind kindOf(mode_t mode) {
  if (S_ISREG(mode)) return EntryKind::file;
  if (S_ISDIR(mode)) return EntryKind::directory;
  if (S_ISLNK(mode)) return EntryKind::symlink;
  return EntryKind::other;
}

std::int64_t mtimeMillis(const struct stat &info) {
#ifdef __linux__
  return static_cast<std::int64_t>(info.st_mtim.tv_sec) * 1000 + info.st_mtim.tv_nsec / 1000000;
#else
  return static_cast<std::int64_t>(info.st_mtime) * 1000;
#endif
}

}  // namespace

std::string errnoCode(int code) {
  switch (code) {
    case EACCES: return "EACCES";
    case EEXIST: return "EEXIST";
    case EINVAL: return "EINVAL";
    case EIO: return "EIO";
    case EISDIR: return "EISDIR";
    case ENOENT: return "ENOENT";
    case ENOTDIR: return "ENOTDIR";
    case ENOTEMPTY: return "ENOTEMPTY";
    case EPERM: return "EPERM";
    default: return {};
  }
}

PathStat statDetailed(const std::string &path, bool follow) {
  PathStat out;
  struct stat info {};
  const int result = follow ? ::stat(path.c_str(), &info) : ::lstat(path.c_str(), &info);
  if (result != 0) {
    out.errorCode = errno;
    out.errorMessage = std::strerror(out.errorCode);
    return out;
  }
  out.ok = true;
  out.kind = kindOf(info.st_mode);
  out.size = static_cast<std::int64_t>(info.st_size);
  out.mtimeMs = mtimeMillis(info);
  out.mode = static_cast<std::uint32_t>(info.st_mode);
  return out;
}

bool listDetailed(const std::string &directory, std::vector<DirectoryEntryInfo> &entries, HostError &error) {
  entries.clear();
  DIR *handle = ::opendir(directory.c_str());
  if (handle == nullptr) {
    setError(error, errno);
    return false;
  }
  while (true) {
    errno = 0;
    struct dirent *item = ::readdir(handle);
    if (item == nullptr) {
      const int code = errno;
      if (code != 0) {
        ::closedir(handle);
        setError(error, code);
        return false;
      }
      break;
    }
    const std::string name = item->d_name;
    if (name == "." || name == "..") continue;
    EntryKind kind = EntryKind::other;
    switch (item->d_type) {
      case DT_REG: kind = EntryKind::file; break;
      case DT_DIR: kind = EntryKind::directory; break;
      case DT_LNK: kind = EntryKind::symlink; break;
      case DT_UNKNOWN: {
        const std::string child = directory == "/" ? "/" + name
                                  : !directory.empty() && directory.back() == '/' ? directory + name
                                                                                   : directory + "/" + name;
        const PathStat status = statDetailed(child, false);
        if (status.ok) kind = status.kind;
        break;
      }
      default: kind = EntryKind::other; break;
    }
    entries.push_back(DirectoryEntryInfo{name, kind});
  }
  ::closedir(handle);
  return true;
}

bool makeDirectories(const std::string &directory, HostError &error) {
  std::error_code code;
  fs::create_directories(directory, code);
  if (code) {
    setError(error, code.value(), code.message());
    return false;
  }
  return true;
}

bool readWhole(const std::string &path, std::vector<std::uint8_t> &bytes, HostError &error) {
  const int descriptor = ::open(path.c_str(), O_RDONLY);
  if (descriptor < 0) {
    setError(error, errno);
    return false;
  }
  bytes.clear();
  std::uint8_t buffer[65536];
  while (true) {
    const ssize_t count = ::read(descriptor, buffer, sizeof buffer);
    if (count < 0) {
      if (errno == EINTR) continue;
      const int code = errno;
      ::close(descriptor);
      setError(error, code);
      return false;
    }
    if (count == 0) break;
    bytes.insert(bytes.end(), buffer, buffer + count);
  }
  if (::close(descriptor) != 0) {
    setError(error, errno);
    return false;
  }
  return true;
}

namespace {

bool writeDescriptor(int descriptor, const std::uint8_t *data, std::size_t size, HostError &error) {
  std::size_t offset = 0;
  while (offset < size) {
    const ssize_t written = ::write(descriptor, data + offset, size - offset);
    if (written < 0) {
      if (errno == EINTR) continue;
      setError(error, errno);
      return false;
    }
    if (written == 0) {
      setError(error, 0, "Short write to temporary file");
      return false;
    }
    offset += static_cast<std::size_t>(written);
  }
  return true;
}

}  // namespace

bool writeWhole(const std::string &path, const std::vector<std::uint8_t> &bytes, HostError &error) {
  const int descriptor = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (descriptor < 0) {
    setError(error, errno);
    return false;
  }
  if (!writeDescriptor(descriptor, bytes.data(), bytes.size(), error)) {
    ::close(descriptor);
    return false;
  }
  if (::close(descriptor) != 0) {
    setError(error, errno);
    return false;
  }
  return true;
}

bool appendWhole(const std::string &path, const std::vector<std::uint8_t> &bytes, HostError &error) {
  const int descriptor = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0666);
  if (descriptor < 0) {
    setError(error, errno);
    return false;
  }
  if (!writeDescriptor(descriptor, bytes.data(), bytes.size(), error)) {
    ::close(descriptor);
    return false;
  }
  if (::close(descriptor) != 0) {
    setError(error, errno);
    return false;
  }
  return true;
}

bool removeTree(const std::string &path, HostError &error) {
  std::error_code code;
  fs::remove_all(path, code);
  if (code) {
    setError(error, code.value(), code.message());
    return false;
  }
  return true;
}

bool renamePath(const std::string &from, const std::string &to, HostError &error) {
  if (::rename(from.c_str(), to.c_str()) != 0) {
    setError(error, errno);
    return false;
  }
  return true;
}

bool realPath(const std::string &path, std::string &out, HostError &error) {
  char *resolved = ::realpath(path.c_str(), nullptr);
  if (resolved == nullptr) {
    setError(error, errno);
    return false;
  }
  out = resolved;
  std::free(resolved);
  return true;
}

bool symlinkPath(const std::string &target, const std::string &path, HostError &error) {
  if (::symlink(target.c_str(), path.c_str()) != 0) {
    setError(error, errno);
    return false;
  }
  return true;
}

HostFile::~HostFile() { closeIgnore(); }

HostFile::HostFile(HostFile &&other) noexcept : descriptor_(other.descriptor_) { other.descriptor_ = -1; }

HostFile &HostFile::operator=(HostFile &&other) noexcept {
  if (this != &other) {
    closeIgnore();
    descriptor_ = other.descriptor_;
    other.descriptor_ = -1;
  }
  return *this;
}

HostFile HostFile::openRead(const std::string &path, HostError &error) {
  const int descriptor = ::open(path.c_str(), O_RDONLY);
  if (descriptor < 0) setError(error, errno);
  return HostFile(descriptor);
}

HostFile HostFile::openExclusive(const std::string &path, int mode, HostError &error) {
  const int descriptor = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, mode);
  if (descriptor < 0) setError(error, errno);
  return HostFile(descriptor);
}

bool HostFile::readRange(std::uint64_t offset, std::uint64_t length, std::vector<std::uint8_t> &out,
                         HostError &error) const {
  if (descriptor_ < 0) {
    setError(error, EBADF);
    return false;
  }
  if (length == 0) return true;
  std::uint64_t total = 0;
  std::uint8_t buffer[65536];
  while (total < length) {
    const std::uint64_t remaining = length - total;
    const std::size_t want = static_cast<std::size_t>(
        std::min<std::uint64_t>(remaining, static_cast<std::uint64_t>(sizeof buffer)));
    const auto position = static_cast<off_t>(offset + total);
    const ssize_t count = ::pread(descriptor_, buffer, want, position);
    if (count < 0) {
      if (errno == EINTR) continue;
      setError(error, errno);
      return false;
    }
    if (count == 0) break;
    out.insert(out.end(), buffer, buffer + count);
    total += static_cast<std::uint64_t>(count);
  }
  return true;
}

bool HostFile::writeAll(const std::uint8_t *data, std::size_t size, HostError &error) const {
  if (descriptor_ < 0) {
    setError(error, EBADF);
    return false;
  }
  return writeDescriptor(descriptor_, data, size, error);
}

bool HostFile::chmod(int mode, HostError &error) const {
  if (descriptor_ < 0) {
    setError(error, EBADF);
    return false;
  }
  if (::fchmod(descriptor_, static_cast<mode_t>(mode)) != 0) {
    setError(error, errno);
    return false;
  }
  return true;
}

bool HostFile::close(HostError &error) {
  if (descriptor_ < 0) return true;
  const int descriptor = descriptor_;
  descriptor_ = -1;
  if (::close(descriptor) != 0) {
    setError(error, errno);
    return false;
  }
  return true;
}

void HostFile::closeIgnore() {
  HostError ignored;
  close(ignored);
}

Stat statPath(const std::string &path) {
  Stat out;
  struct stat info {};
  if (::stat(path.c_str(), &info) != 0) return out;
  out.exists = true;
  out.regular = S_ISREG(info.st_mode);
  out.size = static_cast<int64_t>(info.st_size);
#ifdef __linux__
  out.mtimeMs = static_cast<int64_t>(info.st_mtim.tv_sec) * 1000 + info.st_mtim.tv_nsec / 1000000;
#else
  out.mtimeMs = static_cast<int64_t>(info.st_mtime) * 1000;
#endif
  return out;
}

std::vector<std::string> listNames(const std::string &directory) {
  std::vector<std::string> names;
  std::error_code error;
  fs::directory_iterator iterator(directory, error);
  if (error) return names;
  for (const auto &entry : iterator) {
    std::error_code entryError;
    const std::string name = entry.path().filename().string();
    entryError.clear();
    names.push_back(name);
  }
  return names;
}

std::optional<std::vector<uint8_t>> readFile(const std::string &path) {
  const int fd = ::open(path.c_str(), O_RDONLY);
  if (fd < 0) return std::nullopt;
  std::vector<uint8_t> out;
  uint8_t buffer[65536];
  while (true) {
    const ssize_t count = ::read(fd, buffer, sizeof(buffer));
    if (count < 0) {
      ::close(fd);
      return std::nullopt;
    }
    if (count == 0) break;
    out.insert(out.end(), buffer, buffer + count);
  }
  ::close(fd);
  return out;
}

bool ensurePrivateDirectory(const std::string &directory, std::string &error) {
  std::error_code code;
  if (fs::is_directory(directory, code)) {
    if (::chmod(directory.c_str(), 0700) != 0) {
      error = std::strerror(errno);
      return false;
    }
    return true;
  }
  fs::create_directories(directory, code);
  if (code) {
    error = code.message();
    return false;
  }
  if (!fs::is_directory(directory, code) || code) {
    error = "path is not a directory";
    return false;
  }
  if (::chmod(directory.c_str(), 0700) != 0) {
    error = std::strerror(errno);
    return false;
  }
  return true;
}

bool writePrivateExclusive(const std::string &path, const uint8_t *data, size_t size, std::string &error) {
  const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
  if (fd < 0) {
    error = std::strerror(errno);
    return false;
  }
  size_t offset = 0;
  while (offset < size) {
    const ssize_t written = ::write(fd, data + offset, size - offset);
    if (written <= 0) {
      error = std::strerror(errno);
      ::close(fd);
      return false;
    }
    offset += static_cast<size_t>(written);
  }
  if (::fsync(fd) != 0) {
    error = std::strerror(errno);
    ::close(fd);
    return false;
  }
  if (::close(fd) != 0) {
    error = std::strerror(errno);
    return false;
  }
  if (::chmod(path.c_str(), 0600) != 0) {
    error = std::strerror(errno);
    return false;
  }
  return true;
}

bool renameReplace(const std::string &from, const std::string &to, std::string &error) {
  if (::rename(from.c_str(), to.c_str()) != 0) {
    error = std::strerror(errno);
    return false;
  }
  return true;
}

void removeForce(const std::string &path) {
  std::error_code error;
  fs::remove(path, error);
}

int64_t nowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace lazycode::platform::file_ops
