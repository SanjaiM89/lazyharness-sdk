#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "util/glob.hpp"

namespace lazycode::util::fs_util {

class FileSystemError : public std::runtime_error {
 public:
  FileSystemError(std::string method, std::string cause)
      : std::runtime_error("Filesystem operation failed: " + method + (cause.empty() ? "" : ": " + cause)),
        method_(std::move(method)) {}

  [[nodiscard]] const std::string &method() const { return method_; }

 private:
  std::string method_;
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
std::string mimeType(const std::string &path);
std::string normalizePath(const std::string &path);
std::string resolvePath(const std::string &path);
std::string windowsPath(const std::string &path);
const std::vector<std::string> &ignoredDirectories();
std::vector<std::string> ignoreGlobs();
bool contains(const std::string &parent, const std::string &child);
bool overlaps(const std::string &a, const std::string &b);

}  // namespace lazycode::util::fs_util
