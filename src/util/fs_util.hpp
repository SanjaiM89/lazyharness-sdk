#pragma once

#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "util/glob.hpp"

namespace lazycode::util::fs_util {

class PlatformError : public std::runtime_error {
 public:
  PlatformError(std::string tag, std::string code, std::string method, std::string path)
      : std::runtime_error("PlatformError: " + method + " " + path + " (" + tag + "/" + code + ")"),
        tag_(std::move(tag)),
        code_(std::move(code)),
        method_(std::move(method)),
        path_(std::move(path)) {}

  [[nodiscard]] const std::string &tag() const { return tag_; }
  [[nodiscard]] const std::string &code() const { return code_; }
  [[nodiscard]] const std::string &method() const { return method_; }
  [[nodiscard]] const std::string &path() const { return path_; }

 private:
  std::string tag_;
  std::string code_;
  std::string method_;
  std::string path_;
};

struct DirectoryEntry {
  enum class Type { File, Directory, SymbolicLink, Other };

  std::string name;
  Type type = Type::Other;

  bool operator==(const DirectoryEntry &) const = default;
};

enum class UpMode { all, first };
enum class UpType { file, directory };

struct UpOptions {
  std::vector<std::string> targets;
  std::string start;
  std::optional<std::string> stop;
  std::optional<UpMode> mode;
  std::optional<UpType> type;
};

// Injectable filesystem operations for tests. Callbacks throw PlatformError on failure.
struct Hooks {
  std::function<std::string(const std::string &)> realPath;
  std::function<std::string(const std::string &)> readFileString;
  std::function<bool(const std::string &)> isDir;
  std::function<std::vector<DirectoryEntry>(const std::string &)> readDirectoryEntries;
  std::function<bool(const std::string &)> isFile;
  std::function<bool(const std::string &)> exists;
  std::function<DirectoryEntry::Type(const std::string &)> stat;
};

class Service {
 public:
  Service() = default;
  explicit Service(Hooks hooks) : hooks_(std::move(hooks)) {}

  // Resolves to the canonical path; NotFound and access denials fall back to
  // the lexically resolved path, while other failures stay fatal.
  std::string resolve(const std::string &path) const;

  // Reads a file, treating missing files and access denials as absent.
  std::optional<std::string> readFileStringSafe(const std::string &path) const;

  // Whether the path is a directory, following symlinks.
  bool isDir(const std::string &path) const;

  // Whether the path is a regular file, following symlinks.
  bool isFile(const std::string &path) const;

  // Lists immediate children with lstat-style types, so symlinks remain
  // SymbolicLink entries rather than being followed.
  std::vector<DirectoryEntry> readDirectoryEntries(const std::string &path) const;

  // Reports the type at `path`, following symlinks, and throws PlatformError
  // when the path cannot be stat'd.
  DirectoryEntry::Type stat(const std::string &path) const;

  // Walks up from `start`, matching target paths against the injected
  // directory, file, or existence checks.
  std::vector<std::string> up(const UpOptions &options) const;

 private:
  Hooks hooks_;
};

class FileSystemError : public std::runtime_error {
 public:
  FileSystemError(std::string method, std::string cause)
      : std::runtime_error("Filesystem operation failed: " + method + (cause.empty() ? "" : ": " + cause)),
        method_(std::move(method)) {}

  [[nodiscard]] const std::string &method() const { return method_; }

 private:
  std::string method_;
};

bool existsSafe(const std::string &path);
bool isDir(const std::string &path);
bool isFile(const std::string &path);
std::optional<std::string> readFileStringSafe(const std::string &path);
schema::Json readJson(const std::string &path);
void writeJson(const std::string &path, const schema::Json &data, std::optional<int> mode = std::nullopt);
void ensureDir(const std::string &path);
void writeWithDirs(const std::string &path, const std::string &content, std::optional<int> mode = std::nullopt);
void writeWithDirs(const std::string &path, const std::vector<uint8_t> &content, std::optional<int> mode = std::nullopt);
std::string resolve(const std::string &path);
std::vector<std::string> up(const UpOptions &options);
std::vector<std::string> findUp(const std::string &target, const std::string &start,
                                std::optional<std::string> stop = std::nullopt);
std::vector<std::string> globUp(const std::string &pattern, const std::string &start,
                                std::optional<std::string> stop = std::nullopt);
std::vector<std::string> scan(const std::string &pattern, const glob::Options &options = {});
bool globMatch(const std::string &pattern, const std::string &filepath);

bool isAccessDenied(const std::error_code &error);
bool isAccessDenied(const PlatformError &error);
std::string mimeType(const std::string &path);
std::string normalizePath(const std::string &path);
std::string resolvePath(const std::string &path);
std::string windowsPath(const std::string &path);
const std::vector<std::string> &ignoredDirectories();
std::vector<std::string> ignoreGlobs();
bool contains(const std::string &parent, const std::string &child);
bool overlaps(const std::string &a, const std::string &b);

}  // namespace lazycode::util::fs_util
