#include "util/git_executable.hpp"

#include <cstdlib>
#include <filesystem>
#include <string_view>

#include "util/lazy.hpp"
#include "util/which.hpp"

namespace lazycode::util {

namespace {

constexpr const char *kDarwinShim = "/usr/bin/git";
constexpr const char *kXcodeSelectLink = "/var/db/xcode_select_link";
const std::vector<std::string> kDefaultDeveloperDirs = {
    "/Applications/Xcode.app/Contents/Developer",
    "/Library/Developer/CommandLineTools",
};

std::optional<std::string> readXcodeSelectLink(const std::string &link) {
  std::error_code ignored;
  if (!std::filesystem::exists(link, ignored)) return std::nullopt;
  const auto resolved = std::filesystem::canonical(link, ignored);
  if (ignored) return std::nullopt;
  return resolved.string();
}

std::string posixJoin(const std::string &dir, const std::string &relative) {
  if (dir.empty() || dir.back() == '/') return dir + relative;
  return dir + "/" + relative;
}

std::string posixResolve(const std::string &input) {
  std::filesystem::path path(input);
  if (!path.is_absolute()) {
    std::error_code ignored;
    path = std::filesystem::current_path(ignored) / path;
  }
  return path.lexically_normal().string();
}

}  // namespace

std::optional<std::string> developerDirFromEnv() {
  const char *raw = std::getenv("DEVELOPER_DIR");
  if (!raw) return std::nullopt;
  std::string value(raw);
  while (!value.empty() && static_cast<unsigned char>(value.front()) <= 0x20) value.erase(value.begin());
  while (!value.empty() && static_cast<unsigned char>(value.back()) <= 0x20) value.pop_back();
  if (value.empty()) return std::nullopt;
  return value;
}

std::vector<std::string> darwinDeveloperDirs(
    std::optional<std::string> developerDir,
    const std::function<std::optional<std::string>(const std::string &)> &readLink) {
  if (developerDir && !developerDir->empty()) return {*developerDir};
  const auto link = readLink ? readLink : readXcodeSelectLink;
  const auto selected = link(kXcodeSelectLink);
  if (selected && !selected->empty()) {
    std::vector<std::string> dirs{*selected};
    dirs.insert(dirs.end(), kDefaultDeveloperDirs.begin(), kDefaultDeveloperDirs.end());
    return dirs;
  }
  return kDefaultDeveloperDirs;
}

std::string resolveGitExecutable(const std::string &platform,
                                 const std::optional<std::string> &resolved,
                                 const GitExecutableOptions &options) {
  if (platform == "win32") {
    if (!resolved) return "git";
    std::error_code ignored;
    return std::filesystem::absolute(*resolved, ignored).lexically_normal().string();
  }
  if (platform != "darwin" || !resolved) return "git";
  const std::string full = posixResolve(*resolved);
  if (full != kDarwinShim) return full;
  const auto exists = options.exists ? options.exists
                                     : [](const std::string &file) {
                                         std::error_code ignored;
                                         return std::filesystem::exists(file, ignored);
                                       };
  const auto dirs =
      options.developerDirs ? *options.developerDirs : darwinDeveloperDirs();
  for (const auto &dir : dirs) {
    if (dir.empty() || dir.front() != '/') continue;
    const std::string candidate = posixJoin(dir, "usr/bin/git");
    if (candidate != kDarwinShim && exists(candidate)) return candidate;
  }
  return "git";
}

const std::string &gitExecutable() {
  static auto resolved = lazy([] {
    const std::string platform =
#if defined(_WIN32)
        "win32"
#elif defined(__APPLE__)
        "darwin"
#else
        "linux"
#endif
        ;
    std::optional<std::string> found;
    if (platform == "win32" || platform == "darwin") found = which::which("git");
    return resolveGitExecutable(platform, found);
  });
  return resolved();
}

}  // namespace lazycode::util
