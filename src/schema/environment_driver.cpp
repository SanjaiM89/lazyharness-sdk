#include "schema/environment_driver.hpp"

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "schema/environment_exec_defaults.hpp"

namespace lazycode::schema::environment {

namespace {

using platform::ChildProcess;
using platform::Command;
using platform::ExitStatus;
using platform::Spawner;

struct ReleaseOnDestroy {
  std::function<void()> release;

  ReleaseOnDestroy() = default;
  explicit ReleaseOnDestroy(std::function<void()> value) : release(std::move(value)) {}
  ReleaseOnDestroy(const ReleaseOnDestroy &) = delete;
  ReleaseOnDestroy &operator=(const ReleaseOnDestroy &) = delete;
  ~ReleaseOnDestroy() {
    if (release) release();
  }
};

struct LeaseGuard {
  std::function<void()> release;

  LeaseGuard() = default;
  explicit LeaseGuard(std::function<void()> value) : release(std::move(value)) {}
  LeaseGuard(const LeaseGuard &) = delete;
  LeaseGuard &operator=(const LeaseGuard &) = delete;
  ~LeaseGuard() {
    if (release) release();
  }
};

class LeasedChild final : public ChildProcess {
 public:
  LeasedChild(std::shared_ptr<ChildProcess> inner, std::shared_ptr<ReleaseOnDestroy> lease)
      : inner_(std::move(inner)), lease_(std::move(lease)) {}

  int pid() const override { return inner_->pid(); }
  bool running() const override { return inner_->running(); }

  asio::awaitable<Result<void, std::string>> writeStdin(std::string_view bytes) override {
    return inner_->writeStdin(bytes);
  }
  void closeStdin() override { inner_->closeStdin(); }
  asio::awaitable<Result<std::string, std::string>> readStdout() override { return inner_->readStdout(); }
  asio::awaitable<Result<std::string, std::string>> readStderr() override { return inner_->readStderr(); }
  asio::awaitable<ExitStatus> wait() override { return inner_->wait(); }
  void kill(int signal) override { inner_->kill(signal); }
  asio::awaitable<void> terminate(std::chrono::milliseconds forceKillAfter) override {
    return inner_->terminate(forceKillAfter);
  }
  void unref() override { inner_->unref(); }

 private:
  std::shared_ptr<ChildProcess> inner_;
  std::shared_ptr<ReleaseOnDestroy> lease_;
};

std::string acquireDescription(const Json &cause, const std::string &fallback) {
  if (cause.is_object()) {
    const auto message = cause.find("message");
    if (message != cause.end() && message->is_string() && !message->get<std::string>().empty()) {
      return fallback.empty() ? message->get<std::string>() : fallback;
    }
  }
  return fallback;
}

class LazySpawner final : public Spawner {
 public:
  LazySpawner(AcquireDriver acquire, LazyOptions config)
      : acquire_(std::move(acquire)), config_(std::move(config)) {}

  asio::awaitable<Result<std::shared_ptr<ChildProcess>, std::string>> spawn(const Command &command) override {
    if (!acquire_) co_return Result<std::shared_ptr<ChildProcess>, std::string>::err(config_.spawnDescription);
    auto acquired = co_await acquire_();
    if (!acquired) {
      co_return Result<std::shared_ptr<ChildProcess>, std::string>::err(
          acquireDescription(acquired.error(), config_.spawnDescription));
    }
    auto lease = std::make_shared<ReleaseOnDestroy>(std::move(acquired.value().release));
    auto &driver = acquired.value().driver;
    if (!driver.spawner) {
      co_return Result<std::shared_ptr<ChildProcess>, std::string>::err(
          acquireDescription(Json(), config_.spawnDescription));
    }
    auto spawned = co_await driver.spawner->spawn(command);
    if (!spawned) co_return Result<std::shared_ptr<ChildProcess>, std::string>::err(spawned.error());
    co_return Result<std::shared_ptr<ChildProcess>, std::string>::ok(
        std::make_shared<LeasedChild>(spawned.value(), std::move(lease)));
  }

 private:
  AcquireDriver acquire_;
  LazyOptions config_;
};

template <class A, class Use>
asio::awaitable<Result<A, FileError>> withFiles(AcquireDriver acquire, std::string path, Use use) {
  using ResultType = Result<A, FileError>;
  if (!acquire) {
    co_return ResultType::err(Failed{path, Json{{"name", "Error"}, {"message", "driver is unavailable"}}, std::nullopt});
  }
  auto acquired = co_await acquire();
  if (!acquired) {
    Failed failure{path, acquired.error(), std::nullopt};
    if (isTransientLinkFailure(acquired.error())) failure.transient = true;
    co_return ResultType::err(std::move(failure));
  }
  LeaseGuard guard(std::move(acquired.value().release));
  Files files = makeFiles(acquired.value().driver);
  co_return co_await use(files);
}

bool transientJson(const Json &cause) {
  if (!cause.is_object()) return false;
  const auto tag = cause.find("_tag");
  if (tag == cause.end() || !tag->is_string()) return false;
  const std::string kind = tag->get<std::string>();
  if (kind == "Link.Closed") return true;
  if (kind == "WorkspaceDriver.Error") {
    const auto nested = cause.find("cause");
    if (nested == cause.end()) return false;
    return transientJson(*nested);
  }
  if (kind == "Environment.Failed") {
    const auto transient = cause.find("transient");
    return transient != cause.end() && transient->is_boolean() && transient->get<bool>();
  }
  return false;
}

}  // namespace

bool isTransientLinkFailure(const Failed &cause) { return cause.transient == true; }

bool isTransientLinkFailure(const workspace::ProviderError &cause) {
  if (!cause.cause) return false;
  return isTransientLinkFailure(*cause.cause);
}

bool isTransientLinkFailure(const LinkClosedCause &) { return true; }

bool isTransientLinkFailure(const Json &cause) { return transientJson(cause); }

bool isTransientLinkFailure(std::nullptr_t) { return false; }

Driver lazy(AcquireDriver acquire, LazyOptions config) {
  Driver driver;
  driver.options = config.options;
  driver.spawner = std::make_shared<LazySpawner>(acquire, config);

  driver.spawnToFile = [acquire, config](SpawnToFileInput input) -> asio::awaitable<Result<SpawnedFileProcess, SpawnToFileError>> {
    using ResultType = Result<SpawnedFileProcess, SpawnToFileError>;
    if (!acquire) {
      co_return ResultType::err(SpawnToFileError{
          .module = config.module,
          .method = "spawn",
          .description = config.spawnDescription,
      });
    }
    auto acquired = co_await acquire();
    if (!acquired) {
      co_return ResultType::err(SpawnToFileError{
          .module = config.module,
          .method = "spawn",
          .description = acquireDescription(acquired.error(), config.spawnDescription),
      });
    }
    auto lease = std::make_shared<ReleaseOnDestroy>(std::move(acquired.value().release));
    auto &acquiredDriver = acquired.value().driver;
    const auto paths = acquiredDriver.options && acquiredDriver.options->path
                           ? *acquiredDriver.options->path
                           : (config.options && config.options->path ? *config.options->path
                                                                     : util::media::PathFlavor(false));
    auto run = acquiredDriver.spawnToFile
                   ? *acquiredDriver.spawnToFile
                   : execSpawnToFile(acquiredDriver.spawner, paths);
    auto result = co_await run(std::move(input));
    if (!result) co_return ResultType::err(std::move(result).error());
    auto value = std::move(result).value();
    SpawnedFileProcess out;
    out.pid = value.pid;
    auto keepAlive = lease;
    out.exit = [inner = std::move(value.exit), keepAlive]() -> asio::awaitable<Result<SpawnedFileExit, SpawnToFileError>> {
      (void)keepAlive;
      if (!inner) co_return Result<SpawnedFileExit, SpawnToFileError>::err(SpawnToFileError{"Environment", "spawnToFile", "process exit is unavailable"});
      co_return co_await inner();
    };
    out.kill = [inner = std::move(value.kill), keepAlive](const std::string &name) -> Result<void, SpawnToFileError> {
      (void)keepAlive;
      if (!inner) return Result<void, SpawnToFileError>::err(SpawnToFileError{"Environment", "spawnToFile", "process kill is unavailable"});
      return inner(name);
    };
    co_return ResultType::ok(std::move(out));
  };

  Files overrides;
  overrides.read = [acquire](const std::string &path, std::optional<ReadRange> range)
      -> asio::awaitable<Result<FileRead, FileError>> {
    co_return co_await withFiles<FileRead>(acquire, path,
                                           [path, range](Files &files) { return files.read(path, range); });
  };
  overrides.write = [acquire](const std::string &path, const std::vector<std::uint8_t> &bytes)
      -> asio::awaitable<Result<void, FileError>> {
    co_return co_await withFiles<void>(acquire, path,
                                       [path, bytes](Files &files) { return files.write(path, bytes); });
  };
  overrides.stat = [acquire](const std::string &path) -> asio::awaitable<Result<FileInfo, FileError>> {
    co_return co_await withFiles<FileInfo>(acquire, path, [path](Files &files) { return files.stat(path); });
  };
  overrides.list = [acquire](const std::string &path) -> asio::awaitable<Result<std::vector<DirEntry>, FileError>> {
    co_return co_await withFiles<std::vector<DirEntry>>(acquire, path,
                                                         [path](Files &files) { return files.list(path); });
  };
  overrides.remove = [acquire](const std::string &path) -> asio::awaitable<Result<void, FileError>> {
    co_return co_await withFiles<void>(acquire, path, [path](Files &files) { return files.remove(path); });
  };
  overrides.move = [acquire](const std::string &from, const std::string &to) -> asio::awaitable<Result<void, FileError>> {
    co_return co_await withFiles<void>(acquire, from,
                                       [from, to](Files &files) { return files.move(from, to); });
  };
  overrides.mkdir = [acquire](const std::string &path) -> asio::awaitable<Result<void, FileError>> {
    co_return co_await withFiles<void>(acquire, path, [path](Files &files) { return files.mkdir(path); });
  };
  overrides.append = [acquire](const std::string &path, const std::vector<std::uint8_t> &bytes)
      -> asio::awaitable<Result<void, FileError>> {
    co_return co_await withFiles<void>(acquire, path,
                                       [path, bytes](Files &files) { return files.append(path, bytes); });
  };
  driver.overrides = std::move(overrides);
  return driver;
}

}  // namespace lazycode::schema::environment
