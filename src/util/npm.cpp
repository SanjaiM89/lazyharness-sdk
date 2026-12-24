#include "util/npm.hpp"

#include <openssl/evp.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "util/flock.hpp"
#include "util/fs_util.hpp"
#include "util/npm_config.hpp"
#include "util/uuid.hpp"

namespace lazycode::util::npm {
namespace {

namespace fs = std::filesystem;
using Json = schema::Json;

constexpr double retentionMs = 7 * 24 * 60 * 60 * 1000;
constexpr double stagingRetentionMs = 60 * 60 * 1000;

std::string lowered(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return text;
}

std::string trim(const std::string &text) {
  const size_t begin = text.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) return {};
  const size_t end = text.find_last_not_of(" \t\r\n");
  return text.substr(begin, end - begin + 1);
}

std::string join(const std::string &base, const std::string &relative) {
  return (fs::path(base) / relative).string();
}

std::string percentDecode(const std::string &value) {
  std::string out;
  for (size_t index = 0; index < value.size(); ++index) {
    if (value[index] == '%' && index + 2 < value.size() &&
        std::isxdigit(static_cast<unsigned char>(value[index + 1])) &&
        std::isxdigit(static_cast<unsigned char>(value[index + 2]))) {
      out += static_cast<char>(std::stoi(value.substr(index + 1, 2), nullptr, 16));
      index += 2;
      continue;
    }
    out += value[index];
  }
  return out;
}

std::string sha256Hex(std::string_view input) {
  EVP_MD_CTX *context = EVP_MD_CTX_new();
  unsigned char digest[EVP_MAX_MD_SIZE];
  unsigned int length = 0;
  EVP_DigestInit_ex(context, EVP_sha256(), nullptr);
  EVP_DigestUpdate(context, input.data(), input.size());
  EVP_DigestFinal_ex(context, digest, &length);
  EVP_MD_CTX_free(context);
  static constexpr char hex[] = "0123456789abcdef";
  std::string out;
  for (unsigned int index = 0; index < length; ++index) {
    out += hex[digest[index] >> 4];
    out += hex[digest[index] & 0xf];
  }
  return out;
}

bool isCommit(const std::string &value) {
  if (value.size() != 40 && value.size() != 64) return false;
  return std::all_of(value.begin(), value.end(),
                     [](unsigned char character) { return std::isxdigit(character) != 0; });
}

bool isGitSpec(std::string_view value) {
  return value.starts_with("git+") || value.starts_with("git://") || value.starts_with("github:") ||
         value.starts_with("gitlab:") || value.starts_with("bitbucket:") || value.starts_with("gist:") ||
         (value.starts_with("git@") && value.find(':') != std::string_view::npos);
}

bool isFileSpec(std::string_view value) {
  return value.starts_with("./") || value.starts_with("../") || value.starts_with("/") ||
         value.starts_with("file:") || value.starts_with("~/");
}

bool isRemoteSpec(std::string_view value) {
  return value.starts_with("http://") || value.starts_with("https://");
}

// A written range rather than an exact version or a dist-tag.
bool isRange(std::string_view spec) {
  if (spec.find_first_of("^~><=*") != std::string_view::npos) return true;
  if (spec.find("||") != std::string_view::npos || spec.find(" - ") != std::string_view::npos) return true;
  if (spec == "x" || spec == "X") return true;
  // x is a wildcard only as a version component (1.x), never inside a tag
  // such as `next`.
  const size_t wildcard = spec.find_first_of("xX");
  if (wildcard == std::string_view::npos || wildcard == 0) return false;
  const char previous = spec[wildcard - 1];
  return std::isdigit(static_cast<unsigned char>(previous)) != 0 || previous == '.' || previous == '*';
}

bool isExactVersion(std::string_view spec) {
  size_t cursor = 0;
  for (int part = 0; part < 3; ++part) {
    const size_t dot = spec.find('.', cursor);
    const size_t end = dot == std::string_view::npos ? spec.size() : dot;
    if (end == cursor) return false;
    for (size_t index = cursor; index < end; ++index) {
      if (std::isdigit(static_cast<unsigned char>(spec[index])) == 0) return false;
    }
    cursor = dot == std::string_view::npos ? spec.size() : dot + 1;
  }
  return true;
}

// The URL Git understands for a spec: git+ prefixes are dropped, shorthand
// hosts expanded, and the fragment is not part of the remote.
std::string gitRemote(const std::string &fetchSpec) {
  std::string remote = fetchSpec;
  auto shorthand = [&remote](const std::string &prefix, const std::string &host) {
    if (!remote.starts_with(prefix)) return false;
    remote = "https://" + host + "/" + remote.substr(prefix.size());
    if (!remote.ends_with(".git")) remote += ".git";
    return true;
  };
  if (shorthand("github:", "github.com") || shorthand("gitlab:", "gitlab.com") ||
      shorthand("bitbucket:", "bitbucket.org") || shorthand("gist:", "gist.github.com")) {
    return remote;
  }
  if (remote.starts_with("git+")) remote.erase(0, 4);
  return remote;
}

std::string gitSlug(const std::string &pkg) {
  std::string target = percentDecode(pkg.substr(0, pkg.find('#')));
  if (target.size() >= 4 && lowered(target.substr(target.size() - 4)) == ".git") {
    target.resize(target.size() - 4);
  }
  const size_t separator = target.find_last_of("/:\\");
  std::string last = separator == std::string::npos ? target : target.substr(separator + 1);
  std::string slug;
  bool dashed = false;
  for (const char character : last) {
    if (std::isalnum(static_cast<unsigned char>(character)) || character == '.' || character == '_' ||
        character == '-') {
      slug += character;
      dashed = false;
    } else if (!dashed) {
      slug += '-';
      dashed = true;
    }
  }
  const size_t begin = slug.find_first_not_of('-');
  if (begin == std::string::npos) return "repository";
  const size_t end = slug.find_last_not_of('-');
  return slug.substr(begin, end - begin + 1);
}

struct RawSpec {
  enum class Kind { registry, git, file, remote, alias } kind = Kind::registry;
  std::string name;
  std::string rawSpec;
  std::string fetchSpec;
  std::optional<std::string> committish;
  std::optional<std::string> gitRange;
  std::optional<std::string> subpath;
};

RawSpec classify(const std::string &pkg) {
  RawSpec raw;
  if (isGitSpec(pkg)) {
    raw.kind = RawSpec::Kind::git;
    raw.fetchSpec = pkg;
    return raw;
  }
  if (isFileSpec(pkg)) {
    raw.kind = RawSpec::Kind::file;
    return raw;
  }
  if (isRemoteSpec(pkg)) {
    raw.kind = RawSpec::Kind::remote;
    return raw;
  }

  const size_t at = pkg.starts_with('@') ? pkg.find('@', 1) : pkg.find('@');
  raw.name = at == std::string::npos ? pkg : pkg.substr(0, at);
  raw.rawSpec = at == std::string::npos ? "" : pkg.substr(at + 1);
  if (raw.rawSpec.starts_with("npm:")) {
    raw.kind = RawSpec::Kind::alias;
    return raw;
  }
  if (isGitSpec(raw.rawSpec)) {
    raw.kind = RawSpec::Kind::git;
    raw.fetchSpec = raw.rawSpec;
  } else if (isFileSpec(raw.rawSpec)) {
    raw.kind = RawSpec::Kind::file;
  } else if (isRemoteSpec(raw.rawSpec)) {
    raw.kind = RawSpec::Kind::remote;
  }
  return raw;
}

void splitGitFragment(RawSpec &raw) {
  const size_t hash = raw.fetchSpec.find('#');
  if (hash == std::string::npos) return;
  std::string fragment = raw.fetchSpec.substr(hash + 1);
  raw.fetchSpec.resize(hash);
  if (const size_t subpath = fragment.find("::path:"); subpath != std::string::npos) {
    raw.subpath = fragment.substr(subpath + 7);
    fragment.resize(subpath);
  }
  if (fragment.starts_with("semver:")) {
    raw.gitRange = fragment.substr(7);
    return;
  }
  if (!fragment.empty()) raw.committish = fragment;
}

// -- service helpers --------------------------------------------------------

std::optional<Json> readJsonSafe(const std::string &path) {
  if (!fs_util::existsSafe(path)) return std::nullopt;
  try {
    return fs_util::readJson(path);
  } catch (const std::exception &) {
    return std::nullopt;
  }
}

double wallMs() {
  return static_cast<double>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
          .count());
}

std::vector<std::string> entriesOf(const std::string &dir) {
  std::vector<std::string> entries;
  std::error_code error;
  for (const auto &entry : fs::directory_iterator(dir, error)) entries.push_back(entry.path().filename().string());
  if (error) return {};
  return entries;
}

bool allDigits(const std::string &value) {
  return !value.empty() && std::all_of(value.begin(), value.end(), [](unsigned char character) {
    return std::isdigit(character) != 0;
  });
}

// Numbered generations, oldest first, skipping rejected ones.
std::vector<std::string> generations(const std::string &dir) {
  const std::vector<std::string> entries = entriesOf(dir);
  std::vector<std::string> result;
  for (const std::string &entry : entries) {
    if (!allDigits(entry)) continue;
    if (std::find(entries.begin(), entries.end(), entry + ".rejected") != entries.end()) continue;
    result.push_back(entry);
  }
  std::sort(result.begin(), result.end(),
            [](const std::string &left, const std::string &right) { return std::stoll(left) < std::stoll(right); });
  return result;
}

std::optional<std::string> current(const std::string &dir) {
  const std::vector<std::string> all = generations(dir);
  if (all.empty()) return std::nullopt;
  return join(dir, all.back());
}

std::optional<std::string> gitRevision(const std::optional<std::string> &resolved) {
  if (!resolved) return std::nullopt;
  const size_t hash = resolved->find('#');
  if (hash == std::string::npos) return std::nullopt;
  size_t end = hash + 1;
  while (end < resolved->size() && std::isxdigit(static_cast<unsigned char>((*resolved)[end])) != 0) ++end;
  const size_t length = end - hash - 1;
  if (length != 40 && length != 64) return std::nullopt;
  return resolved->substr(hash + 1, length);
}

std::string installedName(const std::string &pkg, const std::string &dir, const std::optional<Target> &target) {
  if (target) {
    if (const auto *registry = std::get_if<RegistryTarget>(&*target)) return registry->name;
    if (const auto *git = std::get_if<GitTarget>(&*target); git && git->name) return *git->name;
  }
  const auto manifest = readJsonSafe(join(dir, "package.json"));
  if (manifest && manifest->contains("dependencies") && manifest->at("dependencies").is_object() &&
      !manifest->at("dependencies").empty()) {
    return manifest->at("dependencies").begin().key();
  }
  return pkg;
}

std::optional<std::string> installedRevision(const std::string &root, const std::string &name,
                                             const Target &target) {
  const std::string dir = join(join(root, "node_modules"), name);
  if (std::holds_alternative<RegistryTarget>(target)) {
    const auto manifest = readJsonSafe(join(dir, "package.json"));
    if (manifest && manifest->contains("version") && manifest->at("version").is_string()) {
      return manifest->at("version").get<std::string>();
    }
    return std::nullopt;
  }
  for (const std::string &file :
       {join(root, "package-lock.json"), join(join(root, "node_modules"), ".package-lock.json")}) {
    const auto lock = readJsonSafe(file);
    if (!lock || !lock->contains("packages") || !lock->at("packages").is_object()) continue;
    const Json &packages = lock->at("packages");
    const std::string key = "node_modules/" + name;
    if (!packages.contains(key) || !packages[key].is_object()) continue;
    const Json &entry = packages[key];
    if (entry.contains("resolved") && entry["resolved"].is_string()) {
      if (auto revision = gitRevision(entry["resolved"].get<std::string>())) return revision;
    }
  }
  return std::nullopt;
}

Package metadata(const std::string &root, const std::string &name, const std::string &dir,
                 const std::optional<Target> &target) {
  Package result;
  result.directory = dir;
  result.name = name;
  const auto manifest = readJsonSafe(join(dir, "package.json"));
  std::optional<std::string> manifestVersion;
  if (manifest && manifest->contains("version") && manifest->at("version").is_string()) {
    manifestVersion = manifest->at("version").get<std::string>();
  }
  std::optional<std::string> revision;
  if (target) revision = installedRevision(root, name, *target);
  if (!revision) revision = manifestVersion;
  const bool git = target && std::holds_alternative<GitTarget>(*target);
  result.version = git ? revision : manifestVersion;
  result.revision = revision;
  return result;
}

// npm 9 fails to resolve relative `file:` dependencies inside Git/local
// packages (`ENOENT .../dependency/package.json`). Rewriting them to absolute
// paths before installing keeps the package contents identical. See
// DIVERGENCES.md.
void rewriteFileDependencies(const std::string &dir) {
  std::error_code ignored;
  for (auto it = fs::recursive_directory_iterator(dir, ignored); it != fs::recursive_directory_iterator(); ++it) {
    if (ignored) break;
    const auto &entry = *it;
    const std::string name = entry.path().filename().string();
    if (entry.is_directory() && (name == ".git" || name == "node_modules")) {
      it.disable_recursion_pending();
      continue;
    }
    if (!entry.is_regular_file() || name != "package.json") continue;
    auto manifest = readJsonSafe(entry.path().string());
    if (!manifest || !manifest->is_object()) continue;
    bool changed = false;
    for (const char *section : {"dependencies", "devDependencies", "optionalDependencies"}) {
      if (!manifest->contains(section) || !(*manifest)[section].is_object()) continue;
      for (auto &[key, value] : (*manifest)[section].items()) {
        if (!value.is_string()) continue;
        std::string spec = value.get<std::string>();
        if (!spec.starts_with("file:")) continue;
        std::string relative = spec.substr(5);
        if (!relative.empty() && relative.front() == '/') continue;
        const fs::path target = fs::weakly_canonical(entry.path().parent_path() / relative, ignored);
        if (ignored) continue;
        value = "file:" + target.string();
        changed = true;
      }
    }
    if (changed) std::ofstream(entry.path()) << manifest->dump(2);
  }
}

std::string kebabKey(const std::string &key) {
  if (key.find_first_of("@:/") != std::string::npos) return key;
  std::string out;
  for (const char character : key) {
    if (character >= 'A' && character <= 'Z') {
      out += '-';
      out += static_cast<char>(character - 'A' + 'a');
    } else {
      out += character;
    }
  }
  return out;
}

// npm configuration is passed as CLI flags so it wins over the user's own
// .npmrc files.
std::vector<std::string> configArgs(const Json &config) {
  std::vector<std::string> args;
  for (const auto &[key, value] : config.items()) {
    if (key == "prefix" || key == "argv" || key == "globalconfig" || key == "userconfig") continue;
    const std::string flag = "--" + kebabKey(key);
    if (value.is_boolean()) {
      args.push_back(value.get<bool>() ? flag : "--no-" + kebabKey(key));
    } else if (value.is_array()) {
      for (const Json &item : value) args.push_back(flag + "=" + item.get<std::string>());
    } else if (value.is_number()) {
      args.push_back(flag + "=" + value.dump());
    } else if (value.is_string()) {
      args.push_back(flag + "=" + value.get<std::string>());
    }
  }
  return args;
}

}  // namespace

InstallFailedError::InstallFailedError(std::string dir, std::string cause,
                                       std::optional<std::vector<std::string>> add)
    : std::runtime_error([&] {
        std::string summary = "Failed to install ";
        if (add && !add->empty()) {
          for (size_t index = 0; index < add->size(); ++index) {
            if (index > 0) summary += ", ";
            summary += (*add)[index];
          }
        } else {
          summary += dir;
        }
        return cause.empty() ? summary : summary + ": " + cause;
      }()),
      add_(std::move(add)),
      dir_(std::move(dir)),
      cause_(std::move(cause)) {}

std::string sanitize(const std::string &pkg) {
#ifdef _WIN32
  constexpr std::string_view illegal = "<>:\"|?*";
  std::string out;
  for (const char character : pkg) {
    const bool bad = illegal.find(character) != std::string_view::npos ||
                     static_cast<unsigned char>(character) < 32;
    out += bad ? '_' : character;
  }
  return out;
#else
  return pkg;
#endif
}

std::optional<Target> parse(const std::string &pkg) {
  if (pkg.empty()) return std::nullopt;
  RawSpec raw = classify(pkg);
  switch (raw.kind) {
    case RawSpec::Kind::file:
    case RawSpec::Kind::remote:
    case RawSpec::Kind::alias:
      return std::nullopt;
    case RawSpec::Kind::git:
      break;
    case RawSpec::Kind::registry: {
      if (raw.name.empty()) return std::nullopt;
      RegistryTarget target;
      target.name = raw.name;
      target.spec = raw.rawSpec.empty() ? "latest" : raw.rawSpec;
      target.mutableSpec = !isExactVersion(target.spec);
      target.follows = !raw.rawSpec.empty() && (isRange(target.spec) || target.spec == "latest");
      return Target(target);
    }
  }

  splitGitFragment(raw);
  GitTarget target;
  if (!raw.name.empty()) target.name = raw.name;
  target.slug = gitSlug(pkg);
  target.remote = gitRemote(raw.fetchSpec);
  const bool commit = raw.committish && isCommit(*raw.committish);
  target.mutableSpec = !commit;
  target.follows = raw.gitRange.has_value();
  if (target.mutableSpec && raw.committish) target.ref = raw.committish;
  target.subpath = raw.subpath;
  return Target(target);
}

std::string cacheKey(const std::string &pkg) {
  const auto target = parse(pkg);
  if (target) {
    if (const auto *git = std::get_if<GitTarget>(&*target)) {
      return "git-" + git->slug + "-" + sha256Hex(pkg).substr(0, 12);
    }
    if (const auto *registry = std::get_if<RegistryTarget>(&*target)) {
      return sanitize(registry->name + "@" + registry->spec);
    }
  }
  return sanitize(pkg);
}

bool isRegistryPackage(const std::string &pkg) {
  const auto target = parse(pkg);
  return target && std::holds_alternative<RegistryTarget>(*target);
}

bool isInstallablePackage(const std::string &pkg) { return parse(pkg).has_value(); }

std::optional<std::string> installs(const std::string &pkg) {
  const auto target = parse(pkg);
  if (!target) return std::nullopt;
  if (const auto *registry = std::get_if<RegistryTarget>(&*target)) return registry->name;
  return pkg;
}

Npm::Npm(platform::Spawner &spawner, GlobalService global)
    : global_(std::move(global)), process_(spawner) {}

std::string Npm::directory(const std::string &pkg) const {
  return join(join(global_.cache, "npm"), cacheKey(pkg));
}

asio::awaitable<Result<void, InstallFailedError>> Npm::reify(const std::string &staging,
                                                             const std::string &configDir,
                                                             const std::string &pkg, bool update) {
  using Reified = Result<void, InstallFailedError>;
  std::vector<std::string> args = {"install"};
  for (std::string &arg : configArgs(npm_config::load(configDir))) args.push_back(std::move(arg));
  args.push_back("--prefix=" + staging);
  args.push_back("--no-audit");
  args.push_back("--ignore-scripts");
  args.push_back("--no-progress");
  args.push_back("--no-fund");
  args.push_back("--save-prod");
  args.push_back("--install-links");
  if (update) args.push_back("--prefer-online");
  args.push_back(pkg);

  platform::Command command;
  command.command = "npm";
  command.args = std::move(args);
  auto result = co_await process_.run(std::move(command));
  if (!result) {
    co_return Reified::err(InstallFailedError(staging, result.error().what(), std::vector<std::string>{pkg}));
  }
  if (result->exitCode != 0) {
    co_return Reified::err(InstallFailedError(staging, trim(result->stderrText), std::vector<std::string>{pkg}));
  }
  co_return Reified::ok();
}

asio::awaitable<Result<std::string, std::string>> Npm::git(const std::vector<std::string> &args) {
  platform::Command command;
  command.command = "git";
  command.args = args;
  auto result = co_await process_.run(std::move(command));
  if (!result) co_return Result<std::string, std::string>::err(std::string(result.error().what()));
  if (result->exitCode != 0) co_return Result<std::string, std::string>::err(trim(result->stderrText));
  co_return Result<std::string, std::string>::ok(trim(result->stdoutText));
}

namespace {
struct ReleaseOnExit {
  flock::Lease &lease;
  ~ReleaseOnExit() {
    try {
      lease.release();
    } catch (...) {
    }
  }
};
}  // namespace

asio::awaitable<Result<Package, InstallFailedError>> Npm::install(const std::string &pkg,
                                                                  const std::optional<Target> &target,
                                                                  const std::string &dir, bool update) {
  using Installed = Result<Package, InstallFailedError>;
  try {
    auto lock = flock::acquire("npm-install:" + dir, {.dir = join(global_.state, "locks")});
    ReleaseOnExit release{lock};
    const auto active = current(dir);
    const std::string activeRoot = active.value_or(dir);
    const std::string name = installedName(pkg, activeRoot, target);
    if (active && !update && fs_util::existsSafe(join(join(*active, "node_modules"), name))) {
      co_return Installed::ok(metadata(*active, name, join(join(*active, "node_modules"), name), target));
    }

    fs_util::ensureDir(dir);
    const double startedAt = wallMs();
    const std::string root = fs_util::resolve(dir);
    const std::string staging =
        join(root, ".staging-" + std::to_string(static_cast<long long>(startedAt)) + "-" + uuid());
    const auto cleanup = [&staging] {
      std::error_code ignored;
      fs::remove_all(staging, ignored);
    };

    const GitTarget *gitTarget = target ? std::get_if<GitTarget>(&*target) : nullptr;
    std::optional<std::string> gitCommit;
    if (gitTarget) {
      // Clone every Git package ourselves: the npm CLI cannot install a
      // `::path:` subdirectory, and older npm releases fail to resolve
      // relative `file:` dependencies inside Git packages. The resolved
      // commit is written into the lockfile below so revision reads still see
      // Git provenance.
      const std::string clone = join(staging, ".sources");
      fs_util::ensureDir(staging);
      const std::vector<std::string> cloneArgs = {"clone", "--quiet", gitTarget->remote, clone};
      auto cloned = co_await git(cloneArgs);
      if (!cloned) {
        cleanup();
        co_return Installed::err(InstallFailedError(dir, cloned.error(), std::vector<std::string>{pkg}));
      }
      if (gitTarget->ref) {
        const std::vector<std::string> checkoutArgs = {"-C", clone, "checkout", "--quiet", *gitTarget->ref};
        auto checkedOut = co_await git(checkoutArgs);
        if (!checkedOut) {
          cleanup();
          co_return Installed::err(InstallFailedError(dir, checkedOut.error(), std::vector<std::string>{pkg}));
        }
      }
      const std::vector<std::string> headArgs = {"-C", clone, "rev-parse", "HEAD"};
      auto head = co_await git(headArgs);
      if (!head) {
        cleanup();
        co_return Installed::err(InstallFailedError(dir, head.error(), std::vector<std::string>{pkg}));
      }
      gitCommit = head.value();
      const std::string source = gitTarget->subpath ? join(clone, *gitTarget->subpath) : clone;
      rewriteFileDependencies(source);
      auto staged = co_await reify(staging, dir, source, update);
      if (!staged) {
        cleanup();
        co_return Installed::err(staged.error());
      }
    } else {
      const auto staged = co_await reify(staging, dir, pkg, update);
      if (!staged) {
        cleanup();
        co_return Installed::err(staged.error());
      }
    }
    const std::string installed = installedName(pkg, staging, target);
    if (gitCommit && gitTarget) {
      auto lock = readJsonSafe(join(staging, "package-lock.json"));
      if (lock && lock->contains("packages")) {
        Json &entry = (*lock)["packages"]["node_modules/" + installed];
        if (!entry.is_object()) entry = Json::object();
        std::string resolved = "git+" + gitTarget->remote + "#" + *gitCommit;
        if (gitTarget->subpath) resolved += "::path:" + *gitTarget->subpath;
        entry["resolved"] = resolved;
        std::ofstream(join(staging, "package-lock.json")) << lock->dump(2);
      }
    }
    Package result = metadata(staging, installed, join(join(staging, "node_modules"), installed), target);
    if (!fs_util::isDir(result.directory)) {
      cleanup();
      co_return Installed::err(InstallFailedError(dir, "package not found after install",
                                                   std::vector<std::string>{pkg}));
    }

    if (active) {
      const Package activeEntry =
          metadata(*active, name, join(join(*active, "node_modules"), name), target);
      if (activeEntry.revision && activeEntry.revision == result.revision) {
        cleanup();
        co_return Installed::ok(activeEntry);
      }
    }

    const double completedAt = wallMs();
    const std::vector<std::string> all = generations(dir);
    const long long newest = all.empty() ? 0 : std::stoll(all.back());
    const std::string generation =
        join(dir, std::to_string(std::max(static_cast<long long>(completedAt), newest + 1)));
    std::error_code error;
    fs::rename(staging, generation, error);
    if (error) {
      cleanup();
      co_return Installed::err(InstallFailedError(dir, error.message()));
    }
    result.directory = join(join(generation, "node_modules"), result.name);
    co_return Installed::ok(result);
  } catch (const std::exception &error) {
    co_return Installed::err(InstallFailedError(dir, error.what()));
  }
}

asio::awaitable<Result<Package, InstallFailedError>> Npm::add(const std::string &pkg) {
  co_return co_await install(pkg, parse(pkg), directory(pkg), false);
}

asio::awaitable<Result<Package, InstallFailedError>> Npm::resolve(const std::string &pkg) {
  using Resolved = Result<Package, InstallFailedError>;
  const auto target = parse(pkg);
  const std::string root = directory(pkg);
  const auto generation = current(root);
  const std::string base = generation.value_or(root);
  const std::string name = installedName(pkg, base, target);
  const std::string dir = join(join(base, "node_modules"), name);
  if (!fs_util::existsSafe(dir)) co_return Resolved::ok(Package{.directory = dir, .name = name});
  co_return Resolved::ok(metadata(base, name, dir, target));
}

asio::awaitable<void> Npm::collect(const std::string &dir) {
  const double now = wallMs();
  const std::vector<std::string> completed = generations(dir);
  std::vector<std::string> keep;
  for (size_t index = completed.size() > 2 ? completed.size() - 2 : 0; index < completed.size(); ++index) {
    keep.push_back(completed[index]);
  }
  for (const std::string &name : entriesOf(dir)) {
    double timestamp = 0;
    double maximumAge = retentionMs;
    if (allDigits(name) || (name.ends_with(".rejected") && allDigits(name.substr(0, name.find('.'))))) {
      timestamp = std::stod(name.substr(0, name.find('.')));
    } else if (name.starts_with(".staging-")) {
      const size_t dash = name.find('-', 9);
      timestamp = dash == std::string::npos ? 0 : std::stod(name.substr(9, dash - 9));
      maximumAge = stagingRetentionMs;
    } else {
      continue;
    }
    if (std::find(keep.begin(), keep.end(), name) != keep.end()) continue;
    if (now - timestamp <= maximumAge) continue;
    std::error_code ignored;
    fs::remove_all(join(dir, name), ignored);
  }
  co_return;
}

asio::awaitable<Result<bool, InstallFailedError>> Npm::check(const std::string &pkg) {
  using Checked = Result<bool, InstallFailedError>;
  const auto target = parse(pkg);
  const std::string root = directory(pkg);
  if (!target) {
    co_return Checked::err(
        InstallFailedError(root, "Package checks only support registry and Git package specs"));
  }
  bool mutableSpec = true;
  if (const auto *registry = std::get_if<RegistryTarget>(&*target)) mutableSpec = registry->mutableSpec;
  else mutableSpec = std::get<GitTarget>(*target).mutableSpec;
  if (!mutableSpec) co_return Checked::ok(false);

  const auto generation = current(root);
  const std::string name = installedName(pkg, generation.value_or(root), target);
  std::optional<std::string> installed;
  if (generation) installed = installedRevision(*generation, name, *target);
  if (!installed) {
    co_return Checked::err(InstallFailedError(root, "Package is not installed: " + pkg));
  }

  std::optional<std::string> available;
  if (const auto *registry = std::get_if<RegistryTarget>(&*target)) {
    std::vector<std::string> args = {"view", registry->name + "@" + registry->spec, "version", "--json"};
    for (std::string &arg : configArgs(npm_config::load(root))) args.push_back(std::move(arg));
    platform::Command command{.command = "npm", .args = std::move(args)};
    auto result = co_await process_.run(std::move(command));
    if (result && result->exitCode == 0) {
      const std::string text = trim(result->stdoutText);
      try {
        const Json value = Json::parse(text);
        available = value.is_array() ? value.back().get<std::string>() : value.get<std::string>();
      } catch (const std::exception &) {
      }
    }
  } else {
    const GitTarget &git = std::get<GitTarget>(*target);
    const std::string ref = git.ref.value_or("HEAD");
    platform::Command command{.command = "git", .args = {"ls-remote", git.remote, ref}};
    auto result = co_await process_.run(std::move(command));
    if (result && result->exitCode == 0) {
      const std::string text = trim(result->stdoutText);
      if (!text.empty()) available = text.substr(0, text.find_first_of(" \t"));
    }
  }
  if (!available) {
    co_return Checked::err(InstallFailedError(root, "Package revision not found: " + pkg));
  }
  co_return Checked::ok(*installed != *available);
}

asio::awaitable<Result<Package, InstallFailedError>> Npm::update(const std::string &pkg) {
  const auto target = parse(pkg);
  const std::string dir = directory(pkg);
  if (!target) {
    co_return Result<Package, InstallFailedError>::err(
        InstallFailedError(dir, "Package updates only support registry and Git package specs"));
  }
  bool mutableSpec = true;
  if (const auto *registry = std::get_if<RegistryTarget>(&*target)) mutableSpec = registry->mutableSpec;
  else mutableSpec = std::get<GitTarget>(*target).mutableSpec;
  if (!mutableSpec) co_return co_await add(pkg);

  auto installed = co_await install(pkg, target, dir, true);
  if (installed) co_await collect(dir);
  co_return installed;
}

asio::awaitable<Result<bool, InstallFailedError>> Npm::follows(const std::string &pkg) {
  using Follows = Result<bool, InstallFailedError>;
  const auto target = parse(pkg);
  if (!target) co_return Follows::ok(false);
  if (const auto *registry = std::get_if<RegistryTarget>(&*target)) co_return Follows::ok(registry->follows);
  const GitTarget &git = std::get<GitTarget>(*target);
  if (!git.ref) co_return Follows::ok(git.follows);
  if (git.follows) co_return Follows::ok(true);
  if (isCommit(*git.ref)) co_return Follows::ok(false);

  platform::Command command{.command = "git", .args = {"ls-remote", "--heads", git.remote, *git.ref}};
  auto result = co_await process_.run(std::move(command));
  if (!result) co_return Follows::err(InstallFailedError(directory(pkg), result.error().what()));
  if (result->exitCode != 0) co_return Follows::err(InstallFailedError(directory(pkg), trim(result->stderrText)));
  co_return Follows::ok(!trim(result->stdoutText).empty());
}

asio::awaitable<Result<bool, InstallFailedError>> Npm::reject(const std::string &pkg,
                                                              const std::string &version) {
  using Rejected = Result<bool, InstallFailedError>;
  const auto target = parse(pkg);
  const std::string dir = directory(pkg);
  try {
    auto lock = flock::acquire("npm-install:" + dir, {.dir = join(global_.state, "locks")});
    ReleaseOnExit release{lock};
    const std::vector<std::string> completed = generations(dir);
    if (completed.size() < 2) co_return Rejected::ok(false);
    const std::string newest = completed.back();
    const std::string root = join(dir, newest);
    const std::string name = installedName(pkg, root, target);
    if (metadata(root, name, join(join(root, "node_modules"), name), target).version != version) {
      co_return Rejected::ok(false);
    }
    std::ofstream(join(dir, newest + ".rejected")) << "";
    co_return Rejected::ok(true);
  } catch (const std::exception &error) {
    co_return Rejected::err(InstallFailedError(dir, error.what()));
  }
}

asio::awaitable<Result<std::optional<std::string>, InstallFailedError>> Npm::which(
    const std::string &pkg, const std::optional<std::string> &bin) {
  using Found = Result<std::optional<std::string>, InstallFailedError>;
  const auto target = parse(pkg);
  const std::string root = directory(pkg);
  auto pick = [&](const std::string &dir) -> std::optional<std::string> {
    const std::string binDir = join(join(dir, "node_modules"), ".bin");
    const std::vector<std::string> files = entriesOf(binDir);
    if (files.empty()) return std::nullopt;
    if (bin) {
      if (std::find(files.begin(), files.end(), *bin) == files.end()) return std::nullopt;
      return join(binDir, *bin);
    }
    if (files.size() == 1) return join(binDir, files.front());
    std::string packageName = pkg;
    if (target) {
      if (const auto *registry = std::get_if<RegistryTarget>(&*target)) packageName = registry->name;
      else if (const auto &git = std::get<GitTarget>(*target); git.name) packageName = *git.name;
    }
    const auto manifest = readJsonSafe(join(join(join(dir, "node_modules"), packageName), "package.json"));
    if (manifest && manifest->contains("bin")) {
      const std::string unscoped = packageName.starts_with('@') ? packageName.substr(packageName.find('/') + 1) : packageName;
      const Json &parsed = manifest->at("bin");
      if (parsed.is_string()) return join(binDir, unscoped);
      if (parsed.is_object() && !parsed.empty()) {
        const std::string selected = parsed.contains(unscoped) ? unscoped : parsed.begin().key();
        return join(binDir, selected);
      }
    }
    return join(binDir, files.front());
  };

  const auto generation = current(root);
  if (generation) {
    if (auto selected = pick(*generation)) co_return Found::ok(std::move(selected));
  }
  const auto installed = co_await add(pkg);
  if (!installed) co_return Found::err(installed.error());
  const auto after = current(root);
  if (!after) co_return Found::ok(std::nullopt);
  co_return Found::ok(pick(*after));
}

}  // namespace lazycode::util::npm
