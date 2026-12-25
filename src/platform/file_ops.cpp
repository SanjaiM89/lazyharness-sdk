#include "platform/file_ops.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace lazycode::platform::file_ops {
namespace fs = std::filesystem;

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
