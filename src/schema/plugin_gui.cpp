#include "schema/plugin_gui.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>
#include <utility>

#include "util/fs_util.hpp"

namespace lazycode::schema::plugin_gui {
namespace {

namespace fs = std::filesystem;

bool endsWith(std::string_view value, std::string_view suffix) {
  return value.size() >= suffix.size() && value.substr(value.size() - suffix.size()) == suffix;
}

bool isHiddenDirName(std::string_view name) {
  return (!name.empty() && name.front() == '.') || name == "node_modules" || name == "target";
}

std::string joinPath(const std::string &base, const std::string &name) {
  if (base.empty()) return name;
  if (base.back() == '/') return base + name;
  return base + "/" + name;
}

std::string relativePath(const std::string &root, const std::string &full) {
  std::string rel;
  if (full.size() > root.size() && full.compare(0, root.size(), root) == 0) {
    rel = full.substr(root.size());
    if (!rel.empty() && rel.front() == '/') rel.erase(rel.begin());
  } else {
    std::error_code error;
    rel = fs::path(full).lexically_relative(root).generic_string();
    if (rel.empty()) rel = full;
  }
  for (char &letter : rel) {
    if (letter == '\\') letter = '/';
  }
  return rel;
}

std::optional<std::string> defaultRealPath(const std::string &path) {
  std::error_code error;
  const fs::path resolved = fs::canonical(path, error);
  if (error) return std::nullopt;
  return resolved.string();
}

std::vector<Entry> defaultReadDirectory(const std::string &path) {
  std::error_code error;
  fs::directory_iterator iterator(path, error);
  if (error) return {};
  std::vector<Entry> entries;
  const fs::directory_iterator end;
  while (iterator != end) {
    const fs::directory_entry &item = *iterator;
    Entry entry;
    entry.name = item.path().filename().string();
    std::error_code statusError;
    const fs::file_status status = item.symlink_status(statusError);
    if (!statusError) {
      if (fs::is_symlink(status)) {
        entry.symbolicLink = true;
      } else if (fs::is_directory(status)) {
        entry.directory = true;
      } else if (fs::is_regular_file(status)) {
        entry.file = true;
      }
    }
    entries.push_back(std::move(entry));
    iterator.increment(error);
    if (error) return {};
  }
  return entries;
}

std::optional<FileInfo> defaultStat(const std::string &path) {
  std::error_code error;
  const fs::file_status status = fs::status(path, error);
  if (error) return std::nullopt;
  FileInfo info;
  if (fs::is_directory(status)) {
    info.directory = true;
  } else if (fs::is_regular_file(status)) {
    info.file = true;
    const std::uintmax_t size = fs::file_size(path, error);
    if (error) return std::nullopt;
    info.size = static_cast<std::uint64_t>(size);
  }
  return info;
}

std::optional<std::string> defaultReadFile(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) return std::nullopt;
  std::ostringstream buffer;
  buffer << input.rdbuf();
  if (input.bad()) return std::nullopt;
  return buffer.str();
}

Hooks withDefaults(Hooks hooks) {
  Hooks resolved;
  resolved.realPath = hooks.realPath ? std::move(hooks.realPath) : defaultRealPath;
  resolved.readDirectory = hooks.readDirectory ? std::move(hooks.readDirectory) : defaultReadDirectory;
  resolved.stat = hooks.stat ? std::move(hooks.stat) : defaultStat;
  resolved.readFile = hooks.readFile ? std::move(hooks.readFile) : defaultReadFile;
  return resolved;
}

template <typename T, typename Callback>
std::optional<T> safeCall(const Callback &callback, const std::string &argument) {
  try {
    return callback(argument);
  } catch (...) {
    return std::nullopt;
  }
}

std::vector<Entry> safeReadDirectory(const std::function<std::vector<Entry>(const std::string &)> &callback,
                                     const std::string &path) {
  try {
    return callback(path);
  } catch (...) {
    return {};
  }
}

}  // namespace

bool isKeptGuiFile(std::string_view rel) {
  std::vector<std::string_view> parts;
  std::size_t start = 0;
  while (true) {
    const std::size_t slash = rel.find('/', start);
    if (slash == std::string_view::npos) {
      parts.push_back(rel.substr(start));
      break;
    }
    parts.push_back(rel.substr(start, slash - start));
    start = slash + 1;
  }
  const std::string_view name = parts.back();
  parts.pop_back();
  if (name.empty()) return false;
  for (const std::string_view part : parts) {
    if (isHiddenDirName(part)) return false;
  }
  if (!parts.empty() && parts[0] == "icons" && parts.size() <= 3 && endsWith(name, ".svg")) return true;
  if (name == "plugin.toml") return true;
  if (endsWith(name, ".d.ts")) return false;
  return endsWith(name, ".js") || endsWith(name, ".jsx") || endsWith(name, ".ts") ||
         endsWith(name, ".tsx") || endsWith(name, ".json") || endsWith(name, ".html") ||
         endsWith(name, ".css") || endsWith(name, ".wgsl");
}

std::optional<std::string> decodeUtf8(std::string_view bytes) {
  if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
      static_cast<unsigned char>(bytes[1]) == 0xBB && static_cast<unsigned char>(bytes[2]) == 0xBF) {
    bytes.remove_prefix(3);
  }
  std::size_t index = 0;
  const std::size_t length = bytes.size();
  while (index < length) {
    const unsigned char lead = static_cast<unsigned char>(bytes[index]);
    if (lead <= 0x7F) {
      ++index;
      continue;
    }
    std::size_t continuation = 0;
    unsigned char secondMin = 0x80;
    unsigned char secondMax = 0xBF;
    if (lead >= 0xC2 && lead <= 0xDF) {
      continuation = 1;
    } else if (lead == 0xE0) {
      continuation = 2;
      secondMin = 0xA0;
    } else if ((lead >= 0xE1 && lead <= 0xEC) || lead == 0xEE || lead == 0xEF) {
      continuation = 2;
    } else if (lead == 0xED) {
      continuation = 2;
      secondMax = 0x9F;
    } else if (lead == 0xF0) {
      continuation = 3;
      secondMin = 0x90;
    } else if (lead >= 0xF1 && lead <= 0xF3) {
      continuation = 3;
    } else if (lead == 0xF4) {
      continuation = 3;
      secondMax = 0x8F;
    } else {
      return std::nullopt;
    }
    if (index + 1 >= length) return std::nullopt;
    const unsigned char second = static_cast<unsigned char>(bytes[index + 1]);
    if (second < secondMin || second > secondMax) return std::nullopt;
    for (std::size_t offset = 2; offset <= continuation; ++offset) {
      if (index + offset >= length) return std::nullopt;
      const unsigned char next = static_cast<unsigned char>(bytes[index + offset]);
      if (next < 0x80 || next > 0xBF) return std::nullopt;
    }
    index += continuation + 1;
  }
  return std::string(bytes);
}

ReadResult readGuiFiles(const std::string &directory, Hooks hooks) {
  Hooks fs = withDefaults(std::move(hooks));
  ReadResult result;
  const std::optional<std::string> rootOpt = safeCall<std::string>(fs.realPath, directory);
  if (!rootOpt || rootOpt->empty()) return result;
  const std::string root = *rootOpt;
  std::set<std::string> visited;
  visited.insert(root);
  std::uint64_t totalBytes = 0;
  std::optional<std::string> error;
  std::vector<plugin::GuiFile> files;

  std::function<void(const std::string &, const std::string &, std::size_t)> walk;
  walk = [&](const std::string &rootDir, const std::string &dir, std::size_t depth) {
    if (depth >= kMaxWalkDepth || error) return;
    const std::vector<Entry> entries = safeReadDirectory(fs.readDirectory, dir);
    for (const Entry &entry : entries) {
      if (error) return;
      const std::string full = joinPath(dir, entry.name);
      const std::optional<std::string> resolved =
          entry.symbolicLink ? safeCall<std::string>(fs.realPath, full) : std::optional<std::string>(full);
      if (!resolved || resolved->empty() || !util::fs_util::contains(rootDir, *resolved)) continue;
      const std::optional<FileInfo> info =
          entry.symbolicLink ? safeCall<FileInfo>(fs.stat, *resolved) : std::optional<FileInfo>();
      const bool isDir = info ? info->directory : entry.directory;
      if (isDir) {
        if (isHiddenDirName(entry.name)) continue;
        const std::optional<std::string> canonDir =
            entry.symbolicLink ? resolved : safeCall<std::string>(fs.realPath, full);
        if (!canonDir || canonDir->empty() || !util::fs_util::contains(rootDir, *canonDir) ||
            visited.find(*canonDir) != visited.end()) {
          continue;
        }
        visited.insert(*canonDir);
        walk(rootDir, full, depth + 1);
        continue;
      }
      const bool isFile = info ? info->file : entry.file;
      if (!isFile) continue;
      const std::string rel = relativePath(rootDir, full);
      if (!isKeptGuiFile(rel)) continue;
      if (files.size() >= kMaxFiles) {
        error = "plugin folder exceeds " + std::to_string(kMaxFiles) + " file limit";
        return;
      }
      std::optional<FileInfo> fileInfo = info;
      if (!fileInfo) fileInfo = safeCall<FileInfo>(fs.stat, *resolved);
      if (!fileInfo || !fileInfo->file) continue;
      if (fileInfo->size > kMaxFileBytes) {
        error = "plugin file exceeds " + std::to_string(kMaxFileBytes / (1024 * 1024)) + " MiB limit";
        return;
      }
      const std::optional<std::string> bytes = safeCall<std::string>(fs.readFile, *resolved);
      if (!bytes) continue;
      if (bytes->size() > kMaxFileBytes) {
        error = "plugin file exceeds " + std::to_string(kMaxFileBytes / (1024 * 1024)) + " MiB limit";
        return;
      }
      const std::optional<std::string> content = decodeUtf8(*bytes);
      if (!content) continue;
      const std::uint64_t nextTotal = totalBytes + static_cast<std::uint64_t>(bytes->size());
      if (nextTotal > kMaxTotalBytes) {
        error = "plugin folder exceeds " + std::to_string(kMaxTotalBytes / (1024 * 1024)) + " MiB total size limit";
        return;
      }
      totalBytes = nextTotal;
      files.push_back(plugin::GuiFile{rel, *content});
    }
  };

  walk(root, root, 0);
  if (error) {
    result.error = std::move(error);
    return result;
  }
  std::sort(files.begin(), files.end(), [](const plugin::GuiFile &a, const plugin::GuiFile &b) {
    return a.path < b.path;
  });
  result.files = std::move(files);
  return result;
}

}  // namespace lazycode::schema::plugin_gui
