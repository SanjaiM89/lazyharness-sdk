#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lazycode::util {

// `DEVELOPER_DIR` trimmed, or nothing when unset or empty.
std::optional<std::string> developerDirFromEnv();

std::vector<std::string> darwinDeveloperDirs(
    std::optional<std::string> developerDir = developerDirFromEnv(),
    const std::function<std::optional<std::string>(const std::string &)> &readLink = {});

struct GitExecutableOptions {
  std::optional<std::vector<std::string>> developerDirs;
  std::function<bool(const std::string &)> exists;
};

std::string resolveGitExecutable(const std::string &platform,
                                 const std::optional<std::string> &resolved,
                                 const GitExecutableOptions &options = {});

// The process's Git executable, resolved once.
const std::string &gitExecutable();

}  // namespace lazycode::util
