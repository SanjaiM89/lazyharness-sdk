#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "schema/instructions.hpp"
#include "schema/location.hpp"

namespace lazycode::schema::builtins_instructions {

// A session's working directory as the model writes it, when one is set.
// `machine` names the paired machine holding the directory, when it is not
// this server.
struct Cwd {
  std::string path;
  std::optional<std::string> machine;

  bool operator==(const Cwd &) const = default;
};

// The local location and platform facts the environment instruction needs.
// `git` is "yes" or "no", matching `location.vcs?.type === "git"`.
struct Environment {
  std::string directory;
  std::string projectDirectory;
  std::string git;
  std::string platform;

  bool operator==(const Environment &) const = default;
};

// process.platform for the target platform.
std::string platformName();

// Wall-clock epoch milliseconds, like DateTime.now.
int64_t nowMillis();

// Local calendar date of an epoch-millisecond timestamp, formatted exactly like
// JavaScript's Date.prototype.toDateString(): "Wed Jun 03 2026".
std::string dateString(int64_t epochMillis);

// The `<env>` block for a working directory, leaving out server-only facts for
// a directory on a paired machine.
std::string environmentBlock(const std::optional<Cwd> &cwd, const Environment &local);

std::string preferTemporary(const std::string &path);

// Derives the local environment facts from location and whether its VCS is git.
Environment localEnvironment(const location::Info &info, bool git,
                              std::string platform = platformName());

// Injected equivalent of the InstructionBuiltIns service: `now` supplies wall
// time, and the environment and temporary directory supply the local facts the
// live Location and Global services would provide.
struct Service {
  std::function<int64_t()> now = [] { return nowMillis(); };
  Environment environment;
  std::string temporaryDirectory;

  ::lazycode::util::instructions::List load(std::optional<Cwd> cwd = std::nullopt) const;
};

}  // namespace lazycode::schema::builtins_instructions
