#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/plugin.hpp"

namespace lazycode::schema::plugin_gui {

inline constexpr std::size_t kMaxWalkDepth = 16;
inline constexpr std::size_t kMaxFiles = 512;
inline constexpr std::uint64_t kMaxFileBytes = 2 * 1024 * 1024;
inline constexpr std::uint64_t kMaxTotalBytes = 16 * 1024 * 1024;

// A directory child as reported by readdir with file types (lstat-style).
struct Entry {
  std::string name;
  bool symbolicLink = false;
  bool directory = false;
  bool file = false;

  bool operator==(const Entry &) const = default;
};

// The subset of stat needed by the GUI file scanner.
struct FileInfo {
  bool directory = false;
  bool file = false;
  std::uint64_t size = 0;

  bool operator==(const FileInfo &) const = default;
};

// Injectable filesystem operations for the scanner. Returning std::nullopt
// mirrors the upstream promise catch fallbacks; readDirectory returns an empty
// list on failure. Callbacks may also throw, which the scanner treats the same
// way.
struct Hooks {
  std::function<std::optional<std::string>(const std::string &)> realPath;
  std::function<std::vector<Entry>(const std::string &)> readDirectory;
  std::function<std::optional<FileInfo>(const std::string &)> stat;
  std::function<std::optional<std::string>(const std::string &)> readFile;
};

struct ReadResult {
  std::vector<plugin::GuiFile> files;
  std::optional<std::string> error;
};

// Mirrors `isKeptGuiFile` in upstream plugin/gui.ts.
bool isKeptGuiFile(std::string_view rel);

// Strict fatal UTF-8 decoding with one optional leading BOM stripped.
std::optional<std::string> decodeUtf8(std::string_view bytes);

// Walks a plugin directory and returns the kept GUI files sorted by path, or
// the first limit error encountered.
ReadResult readGuiFiles(const std::string &directory, Hooks hooks = {});

}  // namespace lazycode::schema::plugin_gui
