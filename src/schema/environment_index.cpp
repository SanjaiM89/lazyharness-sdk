#include "schema/environment_index.hpp"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "schema/environment_exec_defaults.hpp"
#include "schema/environment_local.hpp"
#include "util/environment_host.hpp"
#include "util/global.hpp"

namespace lazycode::schema::environment {

namespace {

util::media::PathFlavor hostPath() {
#if defined(_WIN32)
  return util::media::PathFlavor(true);
#else
  return util::media::PathFlavor(false);
#endif
}

bool hostCaseInsensitive() {
#if defined(_WIN32) || defined(__APPLE__)
  return true;
#else
  return false;
#endif
}

std::function<Result<std::string, Json>()> defaultRg() {
  return []() -> Result<std::string, Json> { return Result<std::string, Json>::ok(std::string("rg")); };
}

std::function<Result<std::optional<std::string>, Json>()> hostHome() {
  return []() -> Result<std::optional<std::string>, Json> {
    try {
      const std::string home = util::globalPaths().home;
      if (home.empty()) return Result<std::optional<std::string>, Json>::ok(std::nullopt);
      return Result<std::optional<std::string>, Json>::ok(std::optional<std::string>(home));
    } catch (const std::exception &error) {
      return Result<std::optional<std::string>, Json>::err(
          Json{{"name", "Error"}, {"message", error.what()}});
    }
  };
}

class UnavailableSpawner final : public platform::Spawner {
 public:
  asio::awaitable<Result<std::shared_ptr<platform::ChildProcess>, std::string>> spawn(
      const platform::Command &) override {
    co_return Result<std::shared_ptr<platform::ChildProcess>, std::string>::err(
        std::string(util::environment_host::SpawnError{}.message()));
  }
};

std::shared_ptr<platform::Spawner> unavailablePlatformSpawner() {
  static const auto spawner = std::make_shared<UnavailableSpawner>();
  return spawner;
}

Json errorCause(const std::string &message) {
  return Json{{"name", "Error"}, {"message", message}};
}

}  // namespace

Interface make(ID id, Driver driver, Options options) {
  const util::media::PathFlavor paths =
      options.path ? *options.path
                   : (driver.options && driver.options->path
                          ? *driver.options->path
                          : (options.local == true ? hostPath() : util::media::PathFlavor(false)));

  Interface out;
  out.id = std::move(id);
  out.local = options.local == true;
  out.available = options.available != false;
  out.path = paths;

  if (driver.options) {
    out.caseInsensitive = driver.options->caseInsensitive;
    out.shell = driver.options->shell;
    if (driver.options->home) out.home = driver.options->home;
    if (driver.options->rg) out.rg = *driver.options->rg;
  }
  if (options.caseInsensitive) out.caseInsensitive = *options.caseInsensitive;
  if (options.shell) out.shell = *options.shell;
  if (options.home) out.home = options.home;
  if (options.rg) out.rg = *options.rg;

  out.files = makeFiles(driver);
  out.spawner = driver.spawner;
  out.spawnToFile = driver.spawnToFile ? *driver.spawnToFile : execSpawnToFile(driver.spawner, paths);
  return out;
}

Interface bare(std::shared_ptr<platform::Spawner> spawner) {
  Driver driver;
  driver.spawner = spawner ? std::move(spawner) : unavailablePlatformSpawner();
  Options options;
  options.path = util::media::PathFlavor(false);
  options.available = false;
  return make(localID(), std::move(driver), std::move(options));
}

Interface local(std::shared_ptr<platform::Spawner> spawner) {
  LocalDriver localDriver = makeLocalDriver(std::move(spawner));
  Driver driver;
  driver.spawner = localDriver.spawner;
  driver.overrides = std::move(localDriver.overrides);
  Options options;
  options.local = true;
  options.caseInsensitive = hostCaseInsensitive();
  options.home = hostHome();
  options.rg = defaultRg();
  return make(localID(), std::move(driver), std::move(options));
}

Interface workspace(const std::string &id, Driver driver) {
  Options options;
  options.shell = driver.options && driver.options->shell ? *driver.options->shell : std::string("sh");
  const bool driverDeclaresRg = driver.options && driver.options->rg.has_value();
  if (!driverDeclaresRg) options.rg = defaultRg();
  return make(id, std::move(driver), std::move(options));
}

Interface unavailable(ID id, const Json &cause, const std::string &message) {
  AcquireDriver acquire = [cause]() -> asio::awaitable<Result<AcquiredDriver, Json>> {
    co_return Result<AcquiredDriver, Json>::err(cause);
  };
  LazyOptions lazyOptions;
  lazyOptions.module = "Environment";
  lazyOptions.spawnDescription = message;
  Driver driver = lazy(std::move(acquire), std::move(lazyOptions));
  Options options;
  options.path = util::media::PathFlavor(false);
  options.shell = std::string("sh");
  options.available = false;
  return make(std::move(id), std::move(driver), std::move(options));
}

Interface unavailable(ID id, const std::string &message) {
  return unavailable(std::move(id), errorCause(message), message);
}

}  // namespace lazycode::schema::environment
