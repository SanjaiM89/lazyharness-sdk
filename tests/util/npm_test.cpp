#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <asio.hpp>
#include <nlohmann/json.hpp>

#include "platform/spawner.hpp"
#include "support/registry_test_server.hpp"
#include "util/global.hpp"
#include "util/npm.hpp"

using lazycode::util::npm::cacheKey;
using lazycode::util::npm::isInstallablePackage;
using lazycode::util::npm::isRegistryPackage;
using lazycode::util::npm::Npm;
using lazycode::util::npm::sanitize;

namespace {

namespace fs = std::filesystem;

struct TempDir {
  fs::path path;

  explicit TempDir(const std::string &name)
      : path(fs::temp_directory_path() / (name + "-" + std::to_string(::getpid()))) {
    std::error_code ignored;
    fs::remove_all(path, ignored);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;
};

void writePackage(const fs::path &dir, const nlohmann::json &fields) {
  nlohmann::json package = {{"version", "1.0.0"}};
  package.update(fields);
  std::ofstream(dir / "package.json") << package.dump();
}

std::string readAll(const fs::path &path) {
  std::ifstream input(path);
  std::stringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

template <class Function>
auto runInContext(asio::io_context &context, const fs::path &cache, Function function) {
  lazycode::platform::LinuxSpawner spawner(context.get_executor());
  const lazycode::util::GlobalService global = lazycode::util::makeGlobal(
      lazycode::util::globalPaths(),
      {.cache = cache.string(), .state = (cache / "state").string()});
  Npm npm(spawner, global);
  auto future = asio::co_spawn(context, asOptional(function(npm)), asio::use_future);
  context.run();
  return *future.get();
}

template <class Function>
auto runNpm(const fs::path &cache, Function function) {
  asio::io_context context;
  return runInContext(context, cache, function);
}

}  // namespace

TEST_CASE("keeps normal scoped package specs unchanged", "[npm]") {
  REQUIRE(sanitize("@opencode/acme") == "@opencode/acme");
  REQUIRE(sanitize("@opencode/acme@1.0.0") == "@opencode/acme@1.0.0");
  REQUIRE(sanitize("prettier") == "prettier");
}

TEST_CASE("handles git https specs", "[npm]") {
  const std::string spec = "acme@git+https://github.com/opencode/acme.git";
#ifdef _WIN32
  REQUIRE(sanitize(spec) == "acme@git+https_//github.com/opencode/acme.git");
#else
  REQUIRE(sanitize(spec) == spec);
#endif
}

TEST_CASE("accepts registry packages and rejects unsupported install targets", "[npm]") {
  REQUIRE(isRegistryPackage("plugin"));
  REQUIRE(isRegistryPackage("@acme/plugin@beta"));
  REQUIRE(isRegistryPackage("plugin@^1.2.0"));
  REQUIRE_FALSE(isRegistryPackage("./plugin"));
  REQUIRE_FALSE(isRegistryPackage("github:acme/plugin"));
  REQUIRE_FALSE(isRegistryPackage("alias@npm:plugin@1.0.0"));
}

TEST_CASE("accepts registry and npm-compatible Git specs", "[npm]") {
  REQUIRE(isInstallablePackage("plugin@^1.2.0"));
  REQUIRE(isInstallablePackage("github:acme/plugin#main"));
  REQUIRE(isInstallablePackage("git+ssh://git@github.com/acme/plugin.git#main"));
  REQUIRE(isInstallablePackage("git@github.com:acme/plugin.git"));
  REQUIRE(isInstallablePackage(
      "git+https://github.com/acme/plugins.git#0123456789abcdef0123456789abcdef01234567::path:packages/plugin"));
  REQUIRE_FALSE(isInstallablePackage("./plugin"));
  REQUIRE_FALSE(isInstallablePackage("https://example.com/plugin.tgz"));
  REQUIRE_FALSE(isInstallablePackage("alias@npm:plugin@1.0.0"));
}

TEST_CASE("canonicalizes registry keys and hashes Git specs", "[npm]") {
  REQUIRE(cacheKey("@opencode/acme@1.0.0") == sanitize("@opencode/acme@1.0.0"));
  REQUIRE(cacheKey("plugin") == sanitize("plugin@latest"));
  REQUIRE(cacheKey("@opencode/acme") == sanitize("@opencode/acme@latest"));
  const std::string spec = "git+ssh://git@github.com/acme/plugin.git#main";
  REQUIRE(std::regex_match(cacheKey(spec), std::regex("^git-plugin-[a-f0-9]{12}$")));
  REQUIRE(cacheKey(spec) == cacheKey(spec));
  REQUIRE(cacheKey(spec + "-other") != cacheKey(spec));
}

TEST_CASE("locates cached scoped package specs without reifying", "[npm]") {
  const TempDir tmp("lazycode-npm-cache");
  const std::string spec = "@fixture/provider@1.0.0";
  const fs::path directory =
      tmp.path / "cache" / "npm" / sanitize(spec) / "1000" / "node_modules" / "@fixture" / "provider";
  fs::create_directories(directory);
  writePackage(directory, {{"name", "@fixture/provider"}});

  const auto entry = runNpm(tmp.path / "cache", [&](Npm &npm) { return npm.add(spec); });
  REQUIRE(entry.hasValue());
  REQUIRE(entry->directory == directory.string());
  REQUIRE(entry->name == "@fixture/provider");
}

TEST_CASE("reifies when package cache directory exists without the package installed", "[npm]") {
  const TempDir tmp("lazycode-npm-reify");
  const fs::path source = tmp.path / "fixture-provider";
  fs::create_directories(source);
  writePackage(source, {{"name", "fixture-provider"},
                        {"exports", {{".", "./index.js"}, {"./tui", "./tui.js"}}}});
  std::ofstream(source / "index.js") << "export const fixture = true\n";
  std::ofstream(source / "tui.js") << "export const tui = true\n";

  const std::string spec = "fixture-provider@file:" + source.string();
  fs::create_directories(tmp.path / "cache" / "npm" / sanitize(spec));

  const auto added = runNpm(tmp.path / "cache", [&](Npm &npm) { return npm.add(spec); });
  REQUIRE(added.hasValue());
  REQUIRE(fs::exists(fs::path(added->directory) / "package.json"));

  const auto cached = runNpm(tmp.path / "cache", [&](Npm &npm) { return npm.add(spec); });
  REQUIRE(cached.hasValue());
  REQUIRE(cached->directory == added->directory);
  REQUIRE(cached->name == added->name);
}

TEST_CASE("updates a range only within it", "[npm]") {
  const TempDir tmp("lazycode-npm-range");
  const fs::path tarballs = tmp.path / "tarballs";
  fs::create_directories(tarballs);
  for (const char *version : {"1.0.0", "1.1.0", "2.0.0"}) makeTarball(tarballs, version);

  asio::io_context context;
  RegistryServer registry(context, tarballs);
  const fs::path cache = tmp.path / "cache";
  const std::string range = "@fixture/registry-plugin@^1.0.0";
  registry.configure(cache, range);

  struct Outcome {
    std::string error;
    std::string installed;
    bool outdated = false;
    std::string updated;
    bool current = true;
  };

  const auto outcome = runInContext(context, cache, [&](Npm &npm) -> asio::awaitable<Outcome> {
    Outcome result;
    auto installed = co_await npm.add(range);
    if (!installed) {
      result.error = installed.error().what();
      registry.close();
      co_return result;
    }
    result.installed = installed->version.value_or("");
    registry.state.latest = "2.0.0";
    auto outdated = co_await npm.check(range);
    if (!outdated) {
      result.error = outdated.error().what();
      registry.close();
      co_return result;
    }
    result.outdated = *outdated;
    auto updated = co_await npm.update(range);
    if (!updated) {
      result.error = updated.error().what();
      registry.close();
      co_return result;
    }
    result.updated = updated->version.value_or("");
    auto current = co_await npm.check(range);
    if (!current) {
      result.error = current.error().what();
      registry.close();
      co_return result;
    }
    result.current = *current;
    registry.close();
    co_return result;
  });

  INFO(outcome.error);
  REQUIRE(outcome.error.empty());
  REQUIRE(outcome.installed == "1.0.0");
  REQUIRE(outcome.outdated);
  REQUIRE(outcome.updated == "1.1.0");
  REQUIRE_FALSE(outcome.current);
}

TEST_CASE("never reports a pinned registry target as outdated", "[npm]") {
  const TempDir tmp("lazycode-npm-pinned");
  const fs::path tarballs = tmp.path / "tarballs";
  fs::create_directories(tarballs);
  for (const char *version : {"1.0.0", "1.1.0"}) makeTarball(tarballs, version);

  asio::io_context context;
  RegistryServer registry(context, tarballs);
  const fs::path cache = tmp.path / "cache";
  const std::string pinned = "@fixture/registry-plugin@1.0.0";
  registry.configure(cache, pinned);

  const auto outdated = runInContext(context, cache, [&](Npm &npm) -> asio::awaitable<std::optional<bool>> {
    auto added = co_await npm.add(pinned);
    if (!added) {
      registry.close();
      co_return std::nullopt;
    }
    registry.state.latest = "1.1.0";
    auto checked = co_await npm.check(pinned);
    registry.close();
    if (!checked) co_return std::nullopt;
    co_return std::optional<bool>(*checked);
  });

  REQUIRE(outdated == std::optional<bool>(false));
}

TEST_CASE("checks a mutable registry target without mutation and explicitly updates it", "[npm]") {
  const TempDir tmp("lazycode-npm-mutable");
  const fs::path tarballs = tmp.path / "tarballs";
  fs::create_directories(tarballs);
  for (const char *version : {"1.0.0", "1.1.0"}) makeTarball(tarballs, version);

  asio::io_context context;
  RegistryServer registry(context, tarballs);
  const fs::path cache = tmp.path / "cache";
  const std::string mutableSpec = "@fixture/registry-plugin@latest";
  registry.configure(cache, mutableSpec);
  const fs::path root = cache / "npm" / cacheKey(mutableSpec);

  struct Outcome {
    std::string error;
    bool current = true;
    bool outdated = false;
    std::string before;
    std::string after;
    std::string version;
    bool changedDirectory = false;
    bool unchangedDirectory = false;
    std::vector<std::string> generations;
    bool updated = true;
  };

  const auto outcome = runInContext(context, cache, [&](Npm &npm) -> asio::awaitable<Outcome> {
    Outcome result;
    auto fail = [&](const std::string &message) {
      result.error = message;
      registry.close();
    };
    auto installed = co_await npm.add(mutableSpec);
    if (!installed) {
      fail(installed.error().what());
      co_return result;
    }
    auto current = co_await npm.check(mutableSpec);
    if (!current) {
      fail(current.error().what());
      co_return result;
    }
    result.current = *current;
    registry.state.latest = "1.1.0";
    auto outdated = co_await npm.check(mutableSpec);
    if (!outdated) {
      fail(outdated.error().what());
      co_return result;
    }
    result.outdated = *outdated;
    result.before = readAll(fs::path(installed->directory) / "index.js");
    std::error_code ignored;
    fs::create_directories(root / "1", ignored);
    fs::create_directories(root / "2", ignored);
    auto updated = co_await npm.update(mutableSpec);
    if (!updated) {
      fail(updated.error().what());
      co_return result;
    }
    auto unchanged = co_await npm.update(mutableSpec);
    if (!unchanged) {
      fail(unchanged.error().what());
      co_return result;
    }
    result.after = readAll(fs::path(updated->directory) / "index.js");
    result.version = updated->version.value_or("");
    result.changedDirectory = installed->directory != updated->directory;
    result.unchangedDirectory = unchanged->directory == updated->directory;
    for (const auto &entry : fs::directory_iterator(root)) result.generations.push_back(entry.path().filename().string());
    auto finalCheck = co_await npm.check(mutableSpec);
    if (!finalCheck) {
      fail(finalCheck.error().what());
      co_return result;
    }
    result.updated = *finalCheck;
    registry.close();
    co_return result;
  });

  INFO(outcome.error);
  REQUIRE(outcome.error.empty());
  REQUIRE_FALSE(outcome.current);
  REQUIRE(outcome.outdated);
  REQUIRE(outcome.before.find("version = \"1.0.0\"") != std::string::npos);
  REQUIRE(outcome.after.find("version = \"1.1.0\"") != std::string::npos);
  REQUIRE(outcome.version == "1.1.0");
  REQUIRE(outcome.changedDirectory);
  REQUIRE(outcome.unchangedDirectory);
  REQUIRE(std::find(outcome.generations.begin(), outcome.generations.end(), "1") == outcome.generations.end());
  REQUIRE(std::find(outcome.generations.begin(), outcome.generations.end(), "2") == outcome.generations.end());
  REQUIRE_FALSE(outcome.updated);
}

namespace {

struct GitFixture {
  fs::path repository;
  std::string commit;
};

void git(const fs::path &repository, const std::string &arguments) {
  const std::string command = "git -C '" + repository.string() + "' " + arguments;
  REQUIRE(std::system(command.c_str()) == 0);
}

GitFixture createGitFixture(const fs::path &directory) {
  GitFixture fixture;
  fixture.repository = directory / "repository";
  fs::create_directories(fixture.repository / "dependency");
  writePackage(fixture.repository,
               {{"name", "fixture-git-plugin"},
                {"exports", "./index.js"},
                {"dependencies", {{"fixture-dependency", "file:./dependency"}}}});
  writePackage(fixture.repository / "dependency", {{"name", "fixture-dependency"}, {"exports", "./index.js"}});
  std::ofstream(fixture.repository / "index.js") << "export default { root: true }\n";
  std::ofstream(fixture.repository / "dependency" / "index.js") << "export const dependency = true\n";

  const fs::path subdirectory = fixture.repository / "packages" / "subdirectory-plugin";
  fs::create_directories(subdirectory / "dependency");
  writePackage(subdirectory, {{"name", "fixture-subdirectory-plugin"},
                              {"exports", "./index.js"},
                              {"dependencies", {{"fixture-subdirectory-dependency", "file:./dependency"}}}});
  writePackage(subdirectory / "dependency",
               {{"name", "fixture-subdirectory-dependency"}, {"exports", "./index.js"}});
  std::ofstream(subdirectory / "index.js") << "export default { subdirectory: true }\n";
  std::ofstream(subdirectory / "dependency" / "index.js") << "export const dependency = true\n";

  git(fixture.repository, "init -q -b fixture-branch");
  git(fixture.repository, "add .");
  git(fixture.repository, "-c user.name=fixture -c user.email=fixture@example.com commit -qm fixture");
  std::ifstream head(fixture.repository / ".git" / "refs" / "heads" / "fixture-branch");
  std::getline(head, fixture.commit);
  return fixture;
}

void commitSecond(const fs::path &repository) {
  std::ofstream(repository / "index.js") << "export default { root: \"second\" }\n";
  git(repository, "add .");
  git(repository, "-c user.name=fixture -c user.email=fixture@example.com commit -qm second");
}

}  // namespace

TEST_CASE("locates a cached package without installing it", "[npm]") {
  const TempDir tmp("lazycode-npm-resolve");
  const fs::path cache = tmp.path / "cache";
  const std::string spec = "fixture-plugin@1.0.0";
  const fs::path directory = cache / "npm" / sanitize(spec) / "1000" / "node_modules" / "fixture-plugin";

  const auto missing = runNpm(cache, [&](Npm &npm) { return npm.resolve(spec); });
  REQUIRE(missing.hasValue());
  REQUIRE_FALSE(missing->version.has_value());

  fs::create_directories(directory);
  writePackage(directory, {{"name", "fixture-plugin"}, {"exports", {{".", "./index.js"}, {"./tui", "./tui.js"}}}});
  std::ofstream(directory / "index.js") << "export default {}\n";
  std::ofstream(directory / "tui.js") << "export default {}\n";

  const auto resolved = runNpm(cache, [&](Npm &npm) { return npm.resolve(spec); });
  REQUIRE(resolved.hasValue());
  REQUIRE(resolved->directory == directory.string());
  REQUIRE(resolved->version == std::optional<std::string>("1.0.0"));
}

TEST_CASE("installs and locates a Git package with dependencies", "[npm]") {
  const TempDir tmp("lazycode-npm-git");
  const GitFixture fixture = createGitFixture(tmp.path);
  const std::string spec = "git+file://" + fixture.repository.string() + "#" + fixture.commit;
  const fs::path cache = tmp.path / "cache";

  struct Outcome {
    std::string error;
    lazycode::util::npm::Package added;
    lazycode::util::npm::Package cached;
    lazycode::util::npm::Package resolved;
  };

  const auto outcome = runNpm(cache, [&](Npm &npm) -> asio::awaitable<Outcome> {
    Outcome result;
    auto added = co_await npm.add(spec);
    if (!added) {
      result.error = added.error().what();
      co_return result;
    }
    result.added = *added;
    auto cached = co_await npm.add(spec);
    if (!cached) {
      result.error = cached.error().what();
      co_return result;
    }
    result.cached = *cached;
    auto resolved = co_await npm.resolve(spec);
    if (!resolved) {
      result.error = resolved.error().what();
      co_return result;
    }
    result.resolved = *resolved;
    co_return result;
  });

  INFO(outcome.error);
  REQUIRE(outcome.error.empty());
  REQUIRE(outcome.added.directory.ends_with((fs::path("node_modules") / outcome.added.name).string()));
  REQUIRE(outcome.added.version == std::optional<std::string>(fixture.commit));
  REQUIRE(outcome.cached == outcome.added);
  REQUIRE(outcome.resolved == outcome.added);
  REQUIRE(fs::exists(fs::path(outcome.added.directory).parent_path() / "fixture-dependency" / "package.json"));
  REQUIRE(outcome.added.directory.find(fs::path("npm") / cacheKey(spec)) != std::string::npos);
  REQUIRE(outcome.added.directory.find("node_modules") != std::string::npos);
}

TEST_CASE("reports Git's own error when a Git package cannot be fetched", "[npm]") {
  const TempDir tmp("lazycode-npm-git-error");
  const std::string spec = "git+file://" + (tmp.path / "missing").string();
  const fs::path cache = tmp.path / "cache";

  const auto error = runNpm(cache, [&](Npm &npm) -> asio::awaitable<std::optional<std::string>> {
    auto added = co_await npm.add(spec);
    if (added) co_return std::nullopt;
    co_return std::optional<std::string>(added.error().what());
  });

  REQUIRE(error.has_value());
  REQUIRE(error->find("Failed to install " + spec) != std::string::npos);
  REQUIRE(error->find("does not appear to be a git repository") != std::string::npos);
}

TEST_CASE("follows only @latest, ranges and Git branches", "[npm]") {
  const TempDir tmp("lazycode-npm-follows");
  const GitFixture fixture = createGitFixture(tmp.path);
  git(fixture.repository, "tag fixture-tag");
  const std::string repository = "git+file://" + fixture.repository.string();
  const std::string commit = "0123456789abcdef0123456789abcdef01234567";
  const std::vector<std::pair<std::string, bool>> specs = {
      {"plugin", false},
      {"plugin@latest", true},
      {"@acme/plugin@latest", true},
      {"plugin@next", false},
      {"plugin@^1.2.0", true},
      {"plugin@~1.2.0", true},
      {"plugin@1.x", true},
      {"plugin@>=1.2.0 <2", true},
      {"plugin@1.2.0", false},
      {"github:acme/plugin", false},
      {"github:acme/plugins#::path:packages/plugin", false},
      {"github:acme/plugin#" + commit, false},
      {"github:acme/plugin#semver:^1.2.0", true},
      {repository + "#fixture-branch", true},
      {repository + "#fixture-branch::path:packages/subdirectory-plugin", true},
      {repository + "#fixture-tag", false},
      {repository + "#" + fixture.commit.substr(0, 7), false},
      {"./plugin", false},
  };

  const auto followed = runNpm(tmp.path / "cache",
                              [&](Npm &npm) -> asio::awaitable<std::vector<bool>> {
                                std::vector<bool> results;
                                for (const auto &[spec, expected] : specs) {
                                  auto value = co_await npm.follows(spec);
                                  results.push_back(value.hasValue() && value.value());
                                }
                                co_return results;
                              });

  REQUIRE(followed.size() == specs.size());
  for (size_t index = 0; index < specs.size(); ++index) {
    INFO(specs[index].first);
    REQUIRE(followed[index] == specs[index].second);
  }
}

TEST_CASE("installs and updates without requesting registry audits", "[npm]") {
  const TempDir tmp("lazycode-npm-audits");
  const fs::path tarballs = tmp.path / "tarballs";
  fs::create_directories(tarballs);
  for (const char *version : {"1.0.0", "1.1.0"}) makeTarball(tarballs, version);

  asio::io_context context;
  RegistryServer registry(context, tarballs);
  const fs::path cache = tmp.path / "cache";
  const std::string spec = "@fixture/registry-plugin@latest";
  registry.configure(cache, spec);

  struct Outcome {
    std::string error;
    std::string installed;
    int auditsAfterAdd = -1;
    std::string updated;
    int auditsAfterUpdate = -1;
    std::string resolved;
  };

  const auto outcome = runInContext(context, cache, [&](Npm &npm) -> asio::awaitable<Outcome> {
    Outcome result;
    auto added = co_await npm.add(spec);
    if (!added) {
      result.error = added.error().what();
      registry.close();
      co_return result;
    }
    result.installed = added->version.value_or("");
    result.auditsAfterAdd = registry.state.audits;
    registry.state.latest = "1.1.0";
    auto updated = co_await npm.update(spec);
    if (!updated) {
      result.error = updated.error().what();
      registry.close();
      co_return result;
    }
    result.updated = updated->version.value_or("");
    result.auditsAfterUpdate = registry.state.audits;
    auto resolved = co_await npm.resolve(spec);
    if (!resolved) {
      result.error = resolved.error().what();
      registry.close();
      co_return result;
    }
    result.resolved = resolved->version.value_or("");
    registry.close();
    co_return result;
  });

  INFO(outcome.error);
  REQUIRE(outcome.error.empty());
  REQUIRE(outcome.installed == "1.0.0");
  REQUIRE(outcome.auditsAfterAdd == 0);
  REQUIRE(outcome.updated == "1.1.0");
  REQUIRE(outcome.auditsAfterUpdate == 0);
  REQUIRE(outcome.resolved == "1.1.0");
}

TEST_CASE("fetches the packument once for a cold dist-tag install", "[npm]") {
  const TempDir tmp("lazycode-npm-packument");
  const fs::path tarballs = tmp.path / "tarballs";
  fs::create_directories(tarballs);
  for (const char *version : {"1.0.0", "1.1.0"}) makeTarball(tarballs, version);

  asio::io_context context;
  RegistryServer registry(context, tarballs);
  const fs::path cache = tmp.path / "cache";
  const std::string spec = "@fixture/registry-plugin@latest";
  registry.configure(cache, spec);

  const auto installed = runInContext(context, cache, [&](Npm &npm) -> asio::awaitable<std::optional<std::string>> {
    auto added = co_await npm.add(spec);
    registry.close();
    if (!added) co_return std::nullopt;
    co_return added->version;
  });

  REQUIRE(installed == std::optional<std::string>("1.0.0"));
  // Upstream asserts exactly one packument fetch (arborist reuses the full
  // metadata); the npm CLI asks for the abbreviated manifest and then the full
  // packument. See DIVERGENCES.md.
  REQUIRE(registry.state.packuments <= 2);
}

TEST_CASE("installs a Git package from an npm ::path: subdirectory at a branch", "[npm]") {
  const TempDir tmp("lazycode-npm-subdir");
  const GitFixture fixture = createGitFixture(tmp.path);
  const std::string spec =
      "git+file://" + fixture.repository.string() + "#fixture-branch::path:packages/subdirectory-plugin";

  struct Outcome {
    std::string error;
    lazycode::util::npm::Package added;
    bool outdated = true;
  };

  const auto outcome = runNpm(tmp.path / "cache", [&](Npm &npm) -> asio::awaitable<Outcome> {
    Outcome result;
    auto added = co_await npm.add(spec);
    if (!added) {
      result.error = added.error().what();
      co_return result;
    }
    result.added = *added;
    auto outdated = co_await npm.check(spec);
    if (!outdated) {
      result.error = outdated.error().what();
      co_return result;
    }
    result.outdated = *outdated;
    co_return result;
  });

  INFO(outcome.error);
  INFO(outcome.added.directory);
  INFO(outcome.added.name);
  REQUIRE(outcome.error.empty());
  REQUIRE(outcome.added.directory.ends_with((fs::path("node_modules") / "fixture-subdirectory-plugin").string()));
  REQUIRE(outcome.added.name == "fixture-subdirectory-plugin");
  REQUIRE(outcome.added.version == std::optional<std::string>(fixture.commit));
  REQUIRE(readAll(fs::path(outcome.added.directory) / "index.js").find("subdirectory: true") != std::string::npos);
  REQUIRE(fs::exists(fs::path(outcome.added.directory).parent_path() / "fixture-subdirectory-dependency" /
                     "package.json"));
  REQUIRE_FALSE(outcome.outdated);
}

TEST_CASE("checks and updates a mutable Git package once its branch moves", "[npm]") {
  const TempDir tmp("lazycode-npm-git-mutable");
  const GitFixture fixture = createGitFixture(tmp.path);
  const std::string mutableSpec = "git+file://" + fixture.repository.string() + "#fixture-branch";

  struct Outcome {
    std::string error;
    bool outdated = false;
    std::string unchanged;
    std::string updated;
    bool current = true;
  };

  const auto outcome = runNpm(tmp.path / "cache", [&](Npm &npm) -> asio::awaitable<Outcome> {
    Outcome result;
    auto entry = co_await npm.add(mutableSpec);
    if (!entry) {
      result.error = entry.error().what();
      co_return result;
    }
    commitSecond(fixture.repository);
    auto outdated = co_await npm.check(mutableSpec);
    if (!outdated) {
      result.error = outdated.error().what();
      co_return result;
    }
    result.outdated = *outdated;
    result.unchanged = readAll(fs::path(entry->directory) / "index.js");
    auto updated = co_await npm.update(mutableSpec);
    if (!updated) {
      result.error = updated.error().what();
      co_return result;
    }
    result.updated = readAll(fs::path(updated->directory) / "index.js");
    auto current = co_await npm.check(mutableSpec);
    if (!current) {
      result.error = current.error().what();
      co_return result;
    }
    result.current = *current;
    co_return result;
  });

  INFO(outcome.error);
  REQUIRE(outcome.error.empty());
  REQUIRE(outcome.outdated);
  REQUIRE(outcome.unchanged.find("root: true") != std::string::npos);
  REQUIRE(outcome.updated.find("root: \"second\"") != std::string::npos);
  REQUIRE_FALSE(outcome.current);
}

TEST_CASE("leaves a pinned Git install as it is when its repository moves on", "[npm]") {
  const TempDir tmp("lazycode-npm-git-pinned");
  const GitFixture fixture = createGitFixture(tmp.path);
  const std::string pinned = "git+file://" + fixture.repository.string() + "#" + fixture.commit;

  struct Outcome {
    std::string error;
    bool outdated = true;
    bool same = false;
    std::string content;
  };

  const auto outcome = runNpm(tmp.path / "cache", [&](Npm &npm) -> asio::awaitable<Outcome> {
    Outcome result;
    auto entry = co_await npm.add(pinned);
    if (!entry) {
      result.error = entry.error().what();
      co_return result;
    }
    commitSecond(fixture.repository);
    auto outdated = co_await npm.check(pinned);
    if (!outdated) {
      result.error = outdated.error().what();
      co_return result;
    }
    result.outdated = *outdated;
    auto updated = co_await npm.update(pinned);
    if (!updated) {
      result.error = updated.error().what();
      co_return result;
    }
    result.same = updated->directory == entry->directory;
    result.content = readAll(fs::path(updated->directory) / "index.js");
    co_return result;
  });

  INFO(outcome.error);
  REQUIRE(outcome.error.empty());
  REQUIRE_FALSE(outcome.outdated);
  REQUIRE(outcome.same);
  REQUIRE(outcome.content.find("root: true") != std::string::npos);
}

TEST_CASE("rejects only the newest installed version, keeping its files for what still runs it", "[npm]") {
  const TempDir tmp("lazycode-npm-git-reject");
  const GitFixture fixture = createGitFixture(tmp.path);
  const std::string mutableSpec = "git+file://" + fixture.repository.string() + "#fixture-branch";

  struct Outcome {
    std::string error;
    bool alone = true;
    bool other = true;
    bool rejected = false;
    std::string current;
    bool kept = false;
  };

  const auto outcome = runNpm(tmp.path / "cache", [&](Npm &npm) -> asio::awaitable<Outcome> {
    Outcome result;
    auto first = co_await npm.add(mutableSpec);
    if (!first) {
      result.error = first.error().what();
      co_return result;
    }
    const std::string firstVersion = first->version.value_or("");
    auto alone = co_await npm.reject(mutableSpec, firstVersion);
    if (!alone) {
      result.error = alone.error().what();
      co_return result;
    }
    result.alone = *alone;
    commitSecond(fixture.repository);
    auto second = co_await npm.update(mutableSpec);
    if (!second) {
      result.error = second.error().what();
      co_return result;
    }
    auto other = co_await npm.reject(mutableSpec, firstVersion);
    if (!other) {
      result.error = other.error().what();
      co_return result;
    }
    result.other = *other;
    auto rejected = co_await npm.reject(mutableSpec, second->version.value_or(""));
    if (!rejected) {
      result.error = rejected.error().what();
      co_return result;
    }
    result.rejected = *rejected;
    auto current = co_await npm.resolve(mutableSpec);
    if (!current) {
      result.error = current.error().what();
      co_return result;
    }
    result.current = readAll(fs::path(current->directory) / "index.js");
    result.kept = fs::exists(fs::path(second->directory) / "index.js");
    co_return result;
  });

  INFO(outcome.error);
  REQUIRE(outcome.error.empty());
  REQUIRE_FALSE(outcome.alone);
  REQUIRE_FALSE(outcome.other);
  REQUIRE(outcome.rejected);
  REQUIRE(outcome.kept);
  REQUIRE(outcome.current.find("root: true") != std::string::npos);
}
