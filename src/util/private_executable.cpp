#include "util/private_executable.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <stdexcept>

#include "util/hash.hpp"
#include "util/uuid.hpp"

namespace lazycode::util::private_executable {

namespace {

std::string validate(const std::string &file, const std::string &expected, const std::string &name) {
  struct stat info {};
  if (::lstat(file.c_str(), &info) != 0) {
    throw std::system_error(errno, std::generic_category(), "lstat " + file);
  }
  if (!S_ISREG(info.st_mode) || S_ISLNK(info.st_mode)) {
    throw std::runtime_error("Unsafe " + name + " executable: " + file);
  }
  const uid_t uid = ::getuid();
  if (info.st_uid != uid) {
    throw std::runtime_error(name + " executable is owned by another user: " + file);
  }
  std::ifstream input(file, std::ios::binary);
  if (!input) throw std::system_error(errno, std::generic_category(), "open " + file);
  std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  if (sha256(bytes) != expected) {
    throw std::runtime_error("Cached " + name + " checksum mismatch: " + file);
  }
  if (::chmod(file.c_str(), 0755) != 0) {
    throw std::system_error(errno, std::generic_category(), "chmod " + file);
  }
  return file;
}

// Returns true when the file is absent, throws on other validation problems.
bool validateIfPresent(const std::string &file, const std::string &expected, const std::string &name) {
  try {
    validate(file, expected, name);
    return true;
  } catch (const std::system_error &error) {
    if (error.code().value() == ENOENT) return false;
    throw;
  }
}

void removeQuietly(const std::string &file) {
  std::error_code ignored;
  ::unlink(file.c_str());
  (void)ignored;
}

}  // namespace

std::string sha256(const std::vector<std::uint8_t> &bytes) {
  return hash::sha256(std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()));
}

void privateDirectory(const std::string &directory, const std::string &name) {
  std::error_code ignored;
  std::filesystem::create_directories(directory, ignored);
  struct stat info {};
  if (::lstat(directory.c_str(), &info) != 0) {
    throw std::system_error(errno, std::generic_category(), "lstat " + directory);
  }
  if (!S_ISDIR(info.st_mode) || S_ISLNK(info.st_mode)) {
    throw std::runtime_error("Unsafe " + name + " directory: " + directory);
  }
  const uid_t uid = ::getuid();
  if (info.st_uid != uid) {
    throw std::runtime_error(name + " directory is owned by another user: " + directory);
  }
  if (::chmod(directory.c_str(), 0700) != 0) {
    throw std::system_error(errno, std::generic_category(), "chmod " + directory);
  }
}

std::string write(const WriteInput &input) {
  const std::string temporary = input.directory + "/" + input.name + "." + std::to_string(::getpid()) + "." +
                                lazycode::util::uuid() + ".tmp";
  const int fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0700);
  if (fd < 0) throw std::system_error(errno, std::generic_category(), "open " + temporary);
  try {
    try {
      std::size_t written = 0;
      while (written < input.bytes.size()) {
        const ssize_t count =
            ::write(fd, input.bytes.data() + written, input.bytes.size() - written);
        if (count < 0) throw std::system_error(errno, std::generic_category(), "write " + temporary);
        written += static_cast<std::size_t>(count);
      }
      if (::fsync(fd) != 0) throw std::system_error(errno, std::generic_category(), "fsync " + temporary);
    } catch (...) {
      ::close(fd);
      throw;
    }
    if (::close(fd) != 0) throw std::system_error(errno, std::generic_category(), "close " + temporary);
    if (::chmod(temporary.c_str(), 0755) != 0) {
      throw std::system_error(errno, std::generic_category(), "chmod " + temporary);
    }
    if (::rename(temporary.c_str(), input.destination.c_str()) != 0) {
      const int renameError = errno;
      try {
        if (validateIfPresent(input.destination, input.sha256, input.name)) {
          removeQuietly(temporary);
          return validate(input.destination, input.sha256, input.name);
        }
      } catch (...) {
        removeQuietly(temporary);
        throw;
      }
      removeQuietly(temporary);
      throw std::system_error(renameError, std::generic_category(), "rename " + input.destination);
    }
  } catch (...) {
    removeQuietly(temporary);
    throw;
  }
  return validate(input.destination, input.sha256, input.name);
}

std::string install(const InstallInput &input) {
  privateDirectory(input.root, input.name);
  const std::string directory = input.root + "/" + input.version + "-" + input.sha256.substr(0, 16);
  privateDirectory(directory, input.name);
  const std::string destination = directory + "/" + input.name;
  bool present = false;
  if (input.replaceInvalid) {
    try {
      present = validateIfPresent(destination, input.sha256, input.name);
    } catch (...) {
      present = false;
    }
  } else {
    present = validateIfPresent(destination, input.sha256, input.name);
  }
  if (present) return destination;
  const std::vector<std::uint8_t> bytes = input.read();
  if (sha256(bytes) != input.sha256) {
    throw std::runtime_error("Embedded " + input.name + " checksum mismatch");
  }
  return write({.directory = directory,
                .destination = destination,
                .name = input.name,
                .bytes = bytes,
                .sha256 = input.sha256});
}

}  // namespace lazycode::util::private_executable
