#include "util/fs_util.hpp"

#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

#include "util/path.hpp"

namespace lazycode::util::fs_util {
namespace {

namespace fs = std::filesystem;

std::string readWholeFile(const std::string &path, const char *method) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    std::error_code error(errno, std::generic_category());
    throw FileSystemError(method, error.message());
  }
  std::stringstream buffer;
  buffer << input.rdbuf();
  if (input.bad()) throw FileSystemError(method, "failed to read file");
  return buffer.str();
}

void writeWholeFile(const std::string &path, const std::string &content, const char *method) {
  const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) throw FileSystemError(method, std::error_code(errno, std::generic_category()).message());
  size_t offset = 0;
  while (offset < content.size()) {
    const ssize_t written = ::write(fd, content.data() + offset, content.size() - offset);
    if (written <= 0) {
      const int saved = errno;
      ::close(fd);
      throw FileSystemError(method, std::error_code(saved, std::generic_category()).message());
    }
    offset += static_cast<size_t>(written);
  }
  ::close(fd);
}

void applyMode(const std::string &path, std::optional<int> mode, const char *method) {
  if (!mode) return;
  if (::chmod(path.c_str(), static_cast<mode_t>(*mode)) != 0)
    throw FileSystemError(method, std::error_code(errno, std::generic_category()).message());
}

bool pathExists(const std::filesystem::path &path) {
  std::error_code error;
  const bool result = fs::exists(path, error);
  return !error && result;
}

std::string joinPath(const std::string &base, const std::string &target) {
  return (fs::path(base) / target).string();
}

std::string extensionOf(const std::string &path) {
  const size_t slash = path.find_last_of("/\\");
  const size_t dot = path.find_last_of('.');
  if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return {};
  std::string extension = path.substr(dot + 1);
  for (char &letter : extension) letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
  return extension;
}

}  // namespace

bool existsSafe(const std::string &path) { return pathExists(path); }

bool isDir(const std::string &path) {
  std::error_code error;
  return fs::is_directory(path, error) && !error;
}

bool isFile(const std::string &path) {
  std::error_code error;
  return fs::is_regular_file(path, error) && !error;
}

bool isAccessDenied(const std::error_code &error) {
  return error == std::errc::permission_denied || error == std::errc::operation_not_permitted;
}

bool isAccessDenied(const PlatformError &error) {
  return error.tag() == "PermissionDenied" || (error.tag() == "Unknown" && error.code() == "EPERM");
}

std::optional<std::string> readFileStringSafe(const std::string &path) {
  return Service().readFileStringSafe(path);
}

schema::Json readJson(const std::string &path) {
  const std::string text = readWholeFile(path, "readJson");
  try {
    return schema::Json::parse(text);
  } catch (const std::exception &error) {
    throw FileSystemError("readJson", error.what());
  }
}

void writeJson(const std::string &path, const schema::Json &data, std::optional<int> mode) {
  writeWholeFile(path, data.dump(2), "writeJson");
  applyMode(path, mode, "writeJson");
}

void ensureDir(const std::string &path) {
  std::error_code error;
  fs::create_directories(path, error);
  if (error) {
    if (isDir(path)) return;
    throw FileSystemError("ensureDir", error.message());
  }
}

void writeFileWithDirsImpl(const std::string &path, const std::string &content, std::optional<int> mode) {
  try {
    writeWholeFile(path, content, "writeWithDirs");
  } catch (const FileSystemError &) {
    const fs::path parent = fs::path(path).parent_path();
    if (parent.empty() || !fs::exists(parent)) {
      if (!parent.empty()) ensureDir(parent.string());
      writeWholeFile(path, content, "writeWithDirs");
    } else {
      throw;
    }
  }
  applyMode(path, mode, "writeWithDirs");
}

void writeWithDirs(const std::string &path, const std::string &content, std::optional<int> mode) {
  writeFileWithDirsImpl(path, content, mode);
}

void writeWithDirs(const std::string &path, const std::vector<uint8_t> &content, std::optional<int> mode) {
  writeFileWithDirsImpl(path, std::string(reinterpret_cast<const char *>(content.data()), content.size()), mode);
}

namespace {

std::string defaultRealPath(const std::string &path) {
  std::error_code error;
  const std::string result = fs::canonical(path, error).string();
  if (!error) return result;
  if (error == std::errc::no_such_file_or_directory) throw PlatformError("NotFound", "ENOENT", "realPath", path);
  if (error == std::errc::permission_denied) throw PlatformError("PermissionDenied", "EACCES", "realPath", path);
  if (error == std::errc::operation_not_permitted) throw PlatformError("Unknown", "EPERM", "realPath", path);
  throw PlatformError("Unknown", error.message(), "realPath", path);
}

std::string defaultReadFileString(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    const int saved = errno;
    if (saved == ENOENT) throw PlatformError("NotFound", "ENOENT", "readFile", path);
    if (saved == EACCES) throw PlatformError("PermissionDenied", "EACCES", "readFile", path);
    if (saved == EPERM) throw PlatformError("Unknown", "EPERM", "readFile", path);
    throw PlatformError("Unknown", std::error_code(saved, std::generic_category()).message(), "readFile", path);
  }
  std::stringstream buffer;
  buffer << input.rdbuf();
  if (input.bad()) throw FileSystemError("readFileStringSafe", "failed to read file");
  return buffer.str();
}

std::string lexicalResolve(const std::string &path) {
  std::error_code error;
  std::string absolute = fs::absolute(path, error).string();
  if (error) absolute = path;
  return fs::path(absolute).lexically_normal().string();
}

PlatformError platformError(const char *method, const std::string &path, const std::error_code &error) {
  if (error == std::errc::no_such_file_or_directory) {
    return PlatformError("NotFound", "ENOENT", method, path);
  }
  if (error == std::errc::permission_denied) {
    return PlatformError("PermissionDenied", "EACCES", method, path);
  }
  if (error == std::errc::operation_not_permitted) {
    return PlatformError("Unknown", "EPERM", method, path);
  }
  return PlatformError("Unknown", error.message(), method, path);
}

DirectoryEntry::Type defaultStat(const std::string &path) {
  std::error_code error;
  const fs::file_status status = fs::status(path, error);
  if (error) throw platformError("stat", path, error);
  if (fs::is_regular_file(status)) return DirectoryEntry::Type::File;
  if (fs::is_directory(status)) return DirectoryEntry::Type::Directory;
  if (fs::is_symlink(status)) return DirectoryEntry::Type::SymbolicLink;
  return DirectoryEntry::Type::Other;
}

std::vector<DirectoryEntry> defaultReadDirectoryEntries(const std::string &path) {
  std::error_code error;
  fs::directory_iterator iterator(path, error);
  if (error) throw platformError("readDirectoryEntries", path, error);

  std::vector<DirectoryEntry> entries;
  const fs::directory_iterator end;
  while (iterator != end) {
    const fs::directory_entry &item = *iterator;
    std::error_code statusError;
    const fs::file_status status = item.symlink_status(statusError);
    DirectoryEntry::Type type = DirectoryEntry::Type::Other;
    if (!statusError) {
      if (fs::is_regular_file(status)) {
        type = DirectoryEntry::Type::File;
      } else if (fs::is_directory(status)) {
        type = DirectoryEntry::Type::Directory;
      } else if (fs::is_symlink(status)) {
        type = DirectoryEntry::Type::SymbolicLink;
      }
    }
    entries.push_back(DirectoryEntry{.name = item.path().filename().string(), .type = type});
    iterator.increment(error);
    if (error) throw platformError("readDirectoryEntries", path, error);
  }
  return entries;
}

}  // namespace

std::string Service::resolve(const std::string &input) const {
  const std::string resolved = lexicalResolve(input);
  try {
    const std::string real = hooks_.realPath ? hooks_.realPath(resolved) : defaultRealPath(resolved);
    return normalizePath(real);
  } catch (const PlatformError &error) {
    if (error.tag() == "NotFound" || isAccessDenied(error)) return normalizePath(resolved);
    throw;
  }
}

std::optional<std::string> Service::readFileStringSafe(const std::string &path) const {
  try {
    return hooks_.readFileString ? hooks_.readFileString(path) : defaultReadFileString(path);
  } catch (const PlatformError &error) {
    if (error.tag() == "NotFound" || isAccessDenied(error)) return std::nullopt;
    throw;
  }
}

bool Service::isDir(const std::string &path) const {
  return hooks_.isDir ? hooks_.isDir(path) : fs_util::isDir(path);
}

bool Service::isFile(const std::string &path) const {
  return hooks_.isFile ? hooks_.isFile(path) : fs_util::isFile(path);
}

std::vector<DirectoryEntry> Service::readDirectoryEntries(const std::string &path) const {
  if (hooks_.readDirectoryEntries) return hooks_.readDirectoryEntries(path);
  return defaultReadDirectoryEntries(path);
}

DirectoryEntry::Type Service::stat(const std::string &path) const {
  if (hooks_.stat) return hooks_.stat(path);
  return defaultStat(path);
}

std::string resolve(const std::string &path) { return Service().resolve(path); }

std::vector<std::string> Service::up(const UpOptions &options) const {
  std::vector<std::string> result;
  std::string current = options.start;
  while (true) {
    for (const std::string &target : options.targets) {
      const std::string search = joinPath(current, target);
      const bool found = options.type == UpType::file ? isFile(search)
                           : options.type == UpType::directory ? isDir(search)
                                                                : hooks_.exists ? hooks_.exists(search)
                                                                                : existsSafe(search);
      if (found) {
        result.push_back(search);
        if (options.mode == UpMode::first) return result;
      }
    }
    if (options.stop && sameDirectory(*options.stop, current)) break;
    const fs::path parent = fs::path(current).parent_path();
    if (parent.empty() || parent.string() == current) break;
    current = parent.string();
  }
  return result;
}

std::vector<std::string> up(const UpOptions &options) { return Service().up(options); }

std::vector<std::string> findUp(const std::string &target, const std::string &start,
                                std::optional<std::string> stop) {
  return up({.targets = {target}, .start = start, .stop = stop});
}

std::vector<std::string> globUp(const std::string &pattern, const std::string &start,
                                std::optional<std::string> stop) {
  std::vector<std::string> result;
  std::string current = start;
  while (true) {
    const auto matches = scan(pattern, {.cwd = current, .absolute = true, .include = glob::Options::Include::file, .dot = true});
    result.insert(result.end(), matches.begin(), matches.end());
    if (stop && sameDirectory(*stop, current)) break;
    const fs::path parent = fs::path(current).parent_path();
    if (parent.empty() || parent.string() == current) break;
    current = parent.string();
  }
  return result;
}

std::vector<std::string> scan(const std::string &pattern, const glob::Options &options) {
  try {
    return glob::scan(pattern, options);
  } catch (const std::exception &error) {
    throw FileSystemError("glob", error.what());
  }
}

bool globMatch(const std::string &pattern, const std::string &filepath) { return glob::match(pattern, filepath); }

std::string mimeType(const std::string &path) {
  static const std::map<std::string, std::string> table = {
      {"html", "text/html"}, {"htm", "text/html"}, {"css", "text/css"}, {"txt", "text/plain"},
      {"md", "text/markdown"}, {"markdown", "text/markdown"}, {"js", "application/javascript"},
      {"mjs", "application/javascript"}, {"json", "application/json"}, {"xml", "application/xml"},
      {"csv", "text/csv"}, {"ts", "video/mp2t"}, {"mts", "video/mp2t"}, {"png", "image/png"},
      {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"gif", "image/gif"}, {"svg", "image/svg+xml"},
      {"webp", "image/webp"}, {"ico", "image/x-icon"}, {"bmp", "image/bmp"}, {"pdf", "application/pdf"},
      {"zip", "application/zip"}, {"gz", "application/gzip"}, {"tar", "application/x-tar"},
      {"mp3", "audio/mpeg"}, {"mp4", "video/mp4"}, {"wav", "audio/wav"}, {"wasm", "application/wasm"},
      {"sh", "application/x-sh"}, {"py", "text/x-script.python"}, {"rs", "text/rustscript"},
      {"go", "text/x-go"}, {"c", "text/x-c"}, {"cpp", "text/x-c++src"}, {"h", "text/x-chdr"},
  };
  const auto found = table.find(extensionOf(path));
  return found == table.end() ? "application/octet-stream" : found->second;
}

std::string normalizePath(const std::string &path) { return path; }

std::string resolvePath(const std::string &path) {
  std::error_code error;
  std::string resolved = fs::absolute(path, error).string();
  if (error) resolved = path;
  const std::string canonical = fs::weakly_canonical(resolved, error).string();
  if (!error) resolved = canonical;
  return normalizePath(resolved);
}

std::string windowsPath(const std::string &path) { return path; }

const std::vector<std::string> &ignoredDirectories() {
  static const std::vector<std::string> directories = {"node_modules", ".git", ".venv", "venv", "__pycache__"};
  return directories;
}

std::vector<std::string> ignoreGlobs() {
  std::string joined;
  for (size_t index = 0; index < ignoredDirectories().size(); ++index) {
    if (index > 0) joined += ",";
    joined += ignoredDirectories()[index];
  }
  std::vector<std::string> out = ignoredDirectories();
  out.push_back("**/{" + joined + "}/**");
  return out;
}

bool contains(const std::string &parent, const std::string &child) {
  // Node path.relative resolves both paths against the working directory and
  // compares them lexically.
  std::error_code error;
  const fs::path base = fs::absolute(parent, error).lexically_normal();
  if (error) return false;
  const fs::path target = fs::absolute(child, error).lexically_normal();
  if (error) return false;
  const fs::path relative = target.lexically_relative(base);
  if (relative.empty()) return false;
  const std::string text = relative.generic_string();
  return text == "." || (!relative.is_absolute() && text != ".." && !text.starts_with("../"));
}

bool overlaps(const std::string &a, const std::string &b) { return contains(a, b) || contains(b, a); }

}  // namespace lazycode::util::fs_util
