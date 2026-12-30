#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lazycode::platform::file_ops {

enum class EntryKind { file, directory, symlink, other };

struct HostError {
  int code = 0;
  std::string message;

  bool ok() const { return code == 0 && message.empty(); }
};

// The POSIX symbolic errno name, or an empty string when code is zero.
std::string errnoCode(int code);

struct PathStat {
  bool ok = false;
  int errorCode = 0;
  std::string errorMessage;
  EntryKind kind = EntryKind::other;
  std::int64_t size = 0;
  std::int64_t mtimeMs = 0;
  std::uint32_t mode = 0;
};

// Follows or does not follow a final symlink, like Node fs.stat/fs.lstat.
PathStat statDetailed(const std::string &path, bool follow);

struct DirectoryEntryInfo {
  std::string name;
  EntryKind kind = EntryKind::other;
};

// Immediate children with their kinds, like fs.readdir({withFileTypes:true}).
bool listDetailed(const std::string &directory, std::vector<DirectoryEntryInfo> &entries, HostError &error);

bool makeDirectories(const std::string &directory, HostError &error);
bool readWhole(const std::string &path, std::vector<std::uint8_t> &bytes, HostError &error);
bool writeWhole(const std::string &path, const std::vector<std::uint8_t> &bytes, HostError &error);
bool appendWhole(const std::string &path, const std::vector<std::uint8_t> &bytes, HostError &error);
bool removeTree(const std::string &path, HostError &error);
bool renamePath(const std::string &from, const std::string &to, HostError &error);
bool realPath(const std::string &path, std::string &out, HostError &error);
bool symlinkPath(const std::string &target, const std::string &path, HostError &error);

// An open host file descriptor with positional reads and sequential writes.
class HostFile {
 public:
  HostFile() = default;
  ~HostFile();
  HostFile(const HostFile &) = delete;
  HostFile &operator=(const HostFile &) = delete;
  HostFile(HostFile &&other) noexcept;
  HostFile &operator=(HostFile &&other) noexcept;

  static HostFile openRead(const std::string &path, HostError &error);
  static HostFile openExclusive(const std::string &path, int mode, HostError &error);

  bool valid() const { return descriptor_ >= 0; }

  // Reads up to length bytes from offset until EOF, appending to out.
  bool readRange(std::uint64_t offset, std::uint64_t length, std::vector<std::uint8_t> &out, HostError &error) const;
  bool writeAll(const std::uint8_t *data, std::size_t size, HostError &error) const;
  bool chmod(int mode, HostError &error) const;
  bool close(HostError &error);
  void closeIgnore();

 private:
  explicit HostFile(int descriptor) : descriptor_(descriptor) {}
  int descriptor_ = -1;
};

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
