#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lazycode::platform::file_ops {

struct Stat {
  bool exists = false;
  bool regular = false;
  int64_t size = 0;
  std::optional<int64_t> mtimeMs;

  bool operator==(const Stat &) const = default;
};

// Follows symlinks, like Node's fs.stat.
Stat statPath(const std::string &path);

// Immediate child names in the directory; empty when it cannot be read.
std::vector<std::string> listNames(const std::string &directory);

// Reads the whole file; nullopt when it cannot be read.
std::optional<std::vector<uint8_t>> readFile(const std::string &path);

// Creates the directory and its parents, then restricts it to the owner.
bool ensurePrivateDirectory(const std::string &directory, std::string &error);

// Creates a new owner-only file (failing when it already exists), writes all
// bytes, flushes them, and closes it.
bool writePrivateExclusive(const std::string &path, const uint8_t *data, size_t size, std::string &error);

// Renames over the destination in one step.
bool renameReplace(const std::string &from, const std::string &to, std::string &error);

// Removes a file or empty directory; ignores a missing path and failures.
void removeForce(const std::string &path);

// Current wall clock time in milliseconds, like Date.now.
int64_t nowMillis();

}  // namespace lazycode::platform::file_ops
