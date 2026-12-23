#pragma once

#include <asio.hpp>

#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "platform/spawner.hpp"
#include "util/global.hpp"
#include "util/process.hpp"
#include "util/result.hpp"

namespace lazycode::util::npm {

// Upstream's InstallFailedError: which specs failed, in which cache directory,
// and the underlying cause.
class InstallFailedError : public std::runtime_error {
 public:
  explicit InstallFailedError(std::string dir, std::string cause = {},
                              std::optional<std::vector<std::string>> add = std::nullopt);

  const std::optional<std::vector<std::string>> &add() const { return add_; }
  const std::string &dir() const { return dir_; }
  const std::string &causeText() const { return cause_; }

 private:
  std::optional<std::vector<std::string>> add_;
  std::string dir_;
  std::string cause_;
};

struct Package {
  std::string directory;
  std::string name;
  std::optional<std::string> version;
  std::optional<std::string> revision;

  bool operator==(const Package &) const = default;
};

// What a package spec names, mirroring the subset of npm-package-arg this
// project uses. File paths, bare URLs and npm aliases parse to nothing.

struct RegistryTarget {
  std::string name;
  // The requested range, tag or version; "latest" for a bare name.
  std::string spec;
  bool mutableSpec = true;
  bool follows = false;
};

struct GitTarget {
  std::optional<std::string> name;
  std::string slug;
  // The repository URL Git can clone, with the fragment removed.
  std::string remote;
  bool mutableSpec = true;
  bool follows = false;
  // The named ref to resolve, when the spec has one and it may move.
  std::optional<std::string> ref;
  // The `::path:` subdirectory of a monorepo package.
  std::optional<std::string> subpath;
};

using Target = std::variant<RegistryTarget, GitTarget>;

// Classifies a registry or Git spec; empty for anything npm cannot install as
// one of those (aliases, local paths, remote tarballs).
std::optional<Target> parse(const std::string &pkg);

// Leaves specs unchanged on POSIX; on Windows replaces characters npm forbids
// in file names.
std::string sanitize(const std::string &pkg);

// The cache directory name for a spec: the canonical registry name@spec, or a
// hashed Git spec.
std::string cacheKey(const std::string &pkg);

bool isRegistryPackage(const std::string &pkg);
bool isInstallablePackage(const std::string &pkg);

// What `pkg` installs: a registry package's name, or the Git source as given.
std::optional<std::string> installs(const std::string &pkg);

// The npm service: installs packages into a generation-based cache using the
// npm CLI and Git, and reports what is installed. Every generation is a
// complete node_modules tree; the newest numbered generation is current.
class Npm {
 public:
  Npm(platform::Spawner &spawner, GlobalService global);

  asio::awaitable<Result<Package, InstallFailedError>> add(const std::string &pkg);
  asio::awaitable<Result<Package, InstallFailedError>> resolve(const std::string &pkg);
  asio::awaitable<Result<bool, InstallFailedError>> check(const std::string &pkg);
  asio::awaitable<Result<Package, InstallFailedError>> update(const std::string &pkg);
  asio::awaitable<Result<bool, InstallFailedError>> follows(const std::string &pkg);
  asio::awaitable<Result<bool, InstallFailedError>> reject(const std::string &pkg, const std::string &version);
  asio::awaitable<Result<std::optional<std::string>, InstallFailedError>> which(
      const std::string &pkg, const std::optional<std::string> &bin = std::nullopt);

 private:
  asio::awaitable<Result<Package, InstallFailedError>> install(const std::string &pkg,
                                                               const std::optional<Target> &target,
                                                               const std::string &dir, bool update);
  asio::awaitable<Result<void, InstallFailedError>> reify(const std::string &staging,
                                                         const std::string &configDir,
                                                         const std::string &pkg, bool update);
  // Runs git, returning trimmed stdout or the failure text.
  asio::awaitable<Result<std::string, std::string>> git(const std::vector<std::string> &args);
  asio::awaitable<void> collect(const std::string &dir);
  std::string directory(const std::string &pkg) const;

  GlobalService global_;
  process::AppProcess process_;
};

}  // namespace lazycode::util::npm
