#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util::glob {

struct Options {
  std::optional<std::string> cwd;
  bool absolute = false;
  enum class Include { file, all };
  Include include = Include::file;
  // Scan defaults to false (the glob package default); match defaults to true.
  std::optional<bool> dot;
  bool symlink = false;
  std::optional<std::vector<std::string>> ignore;
};

// Walks `cwd` (the current directory by default) and returns the paths that
// match `pattern`, relative to `cwd` unless absolute paths were requested.
std::vector<std::string> scan(const std::string &pattern, const Options &options = {});

// minimatch(filepath, pattern, {dot}) with dot defaulting to true.
bool match(std::string_view pattern, std::string_view filepath, std::optional<bool> dot = std::nullopt);

// `match` for one pattern, compiled on first use and reused for every later path.
std::function<bool(std::string_view)> matcher(std::string_view pattern, std::optional<bool> dot = std::nullopt);

}  // namespace lazycode::util::glob
