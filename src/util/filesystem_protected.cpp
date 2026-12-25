#include "util/filesystem_protected.hpp"

#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace lazycode::util::filesystem_protected {
namespace {

// node:path.resolve on POSIX: an absolute argument wins; otherwise prepend the
// working directory, then normalize "." and "..". A root clamps "..".
std::string resolvePath(const std::string &input, const std::string &cwd) {
  const std::string joined =
      (!input.empty() && input.front() == '/') ? input : (cwd.empty() ? "/" + input : cwd + "/" + input);
  std::vector<std::string> segments;
  size_t start = 0;
  while (start <= joined.size()) {
    const size_t slash = joined.find('/', start);
    const std::string part =
        joined.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    if (part.empty() || part == ".") {
      // Nothing to add.
    } else if (part == "..") {
      if (!segments.empty()) segments.pop_back();
    } else {
      segments.push_back(part);
    }
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  std::string result;
  for (const std::string &segment : segments) result += "/" + segment;
  return result.empty() ? "/" : result;
}

std::string currentWorkingDirectory() {
  std::error_code error;
  const std::filesystem::path cwd = std::filesystem::current_path(error);
  if (error) return "/";
  return cwd.string();
}

}  // namespace

bool isHomeIn(const std::string &directory, const std::string &home, const std::string &cwd) {
  if (home.empty()) return false;
  return resolvePath(directory, cwd) == resolvePath(home, cwd);
}

bool isHome(const std::string &directory) {
  const char *home = std::getenv("HOME");
  if (!home || home[0] == '\0') return false;
  return isHomeIn(directory, home, currentWorkingDirectory());
}

std::vector<std::string> namesForPlatform(std::string_view platform) {
  if (platform == "darwin") {
    return {"Music",      "Pictures", "Movies",    "Downloads", "Desktop",
            "Documents",  "Public",   "Applications", "Library"};
  }
  if (platform == "win32") {
    return {"AppData", "Downloads", "Desktop", "Documents", "Pictures", "Music", "Videos", "OneDrive"};
  }
  return {};
}

std::vector<std::string> names() {
#if defined(__APPLE__)
  return namesForPlatform("darwin");
#elif defined(_WIN32)
  return namesForPlatform("win32");
#else
  return namesForPlatform("linux");
#endif
}

}  // namespace lazycode::util::filesystem_protected
