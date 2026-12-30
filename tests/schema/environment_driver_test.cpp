#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "platform/spawner.hpp"
#include "schema/environment_driver.hpp"
#include "schema/environment_exec_defaults.hpp"
#include "schema/environment_index.hpp"
#include "schema/environment_memory.hpp"
#include "schema/workspace.hpp"
#include "util/media.hpp"
#include "../support/awaitable.hpp"

using namespace lazycode::schema::environment;
using lazycode::Result;
using lazycode::schema::Json;
using lazycode::util::media::PathFlavor;
namespace wsp = lazycode::schema::workspace;

namespace {

std::vector<std::uint8_t> bytes(std::string_view value) {
  std::vector<std::uint8_t> out;
  out.reserve(value.size());
  for (const char c : value) out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(c)));
  return out;
}

std::string text(const std::vector<std::uint8_t> &value) {
  return std::string(reinterpret_cast<const char *>(value.data()), value.size());
}

Json errorJson(const std::string &message) {
  return Json{{"name", "Error"}, {"message", message}};
}

Driver memoryDriver(MemoryDriver &memory) {
  Driver driver;
  driver.overrides = memory.files();
  return driver;
}

Driver failingDriver(Json cause, const std::string &description) {
  AcquireDriver acquire = [cause]() -> asio::awaitable<Result<AcquiredDriver, Json>> {
    co_return Result<AcquiredDriver, Json>::err(cause);
  };
  LazyOptions options;
  options.module = "TestDriver";
  options.spawnDescription = description;
  return lazy(std::move(acquire), std::move(options));
}

Json failedJson(bool transient) {
  Json out{{"_tag", "Environment.Failed"}, {"path", "/x"}, {"cause", errorJson("drop")}};
  if (transient) out["transient"] = true;
  return out;
}

}  // namespace

TEST_CASE("acquires and releases per operation and blocks remote drivers from claiming local", "[environment-driver]") {
  auto events = std::make_shared<std::vector<std::string>>();
  MemoryDriver memory;
  Files memoryFiles = memory.files();
  AcquireDriver acquire = [events, memoryFiles]() -> asio::awaitable<Result<AcquiredDriver, Json>> {
    events->push_back("acquire");
    AcquiredDriver acquired;
    acquired.driver.overrides = memoryFiles;
    acquired.release = [events] { events->push_back("release"); };
    co_return Result<AcquiredDriver, Json>::ok(std::move(acquired));
  };
  DriverOptions driverOptions;
  driverOptions.shell = std::string("sh");
  driverOptions.home = []() -> Result<std::optional<std::string>, Json> {
    return Result<std::optional<std::string>, Json>::ok(std::optional<std::string>("/home/sandbox"));
  };
  LazyOptions lazyOptions;
  lazyOptions.module = "TestDriver";
  lazyOptions.spawnDescription = "failed to connect";
  lazyOptions.options = driverOptions;
  Driver driver = lazy(std::move(acquire), std::move(lazyOptions));
  Interface env = workspace("wrk_lazy", driver);

  CHECK_FALSE(env.local);
  REQUIRE(env.shell.has_value());
  CHECK(*env.shell == "sh");
  REQUIRE(static_cast<bool>(env.home));
  REQUIRE(env.home());
  const auto home = env.home().value();
  REQUIRE(home.has_value());
  CHECK(*home == "/home/sandbox");
  CHECK(events->empty());

  REQUIRE(runAwaitable(env.files.write("/hello.txt", bytes("world"))));
  const auto read = runAwaitable(env.files.read("/hello.txt", std::nullopt));
  REQUIRE(read);
  CHECK(text(read.value().bytes) == "world");
  const std::vector<std::string> expected{"acquire", "release", "acquire", "release"};
  CHECK(*events == expected);
}

TEST_CASE("maps acquire failures to Environment.Failed and PlatformError", "[environment-driver]") {
  const Driver failing = failingDriver(errorJson("offline"), "failed to connect");
  Files files = makeFiles(failing);
  const auto fileResult = runAwaitable(files.stat("/x"));
  REQUIRE_FALSE(fileResult);
  const auto &fileError = std::get<Failed>(fileResult.error());
  CHECK(fileError.path == "/x");
  CHECK_FALSE(fileError.transient.has_value());

  const Driver closedDriver = failingDriver(Json{{"_tag", "Link.Closed"}}, "closed");
  const auto closedResult = runAwaitable(makeFiles(closedDriver).stat("/x"));
  REQUIRE_FALSE(closedResult);
  const auto &closedError = std::get<Failed>(closedResult.error());
  CHECK(closedError.transient == true);

  const Driver wrappedClosedDriver = failingDriver(
      Json{{"_tag", "WorkspaceDriver.Error"}, {"message", "closed"}, {"cause", Json{{"_tag", "Link.Closed"}}}},
      "wrapped closed");
  const auto wrappedClosedResult = runAwaitable(makeFiles(wrappedClosedDriver).stat("/x"));
  REQUIRE_FALSE(wrappedClosedResult);
  CHECK(std::get<Failed>(wrappedClosedResult.error()).transient == true);

  const Driver transientFailedDriver = failingDriver(failedJson(true), "transient failed");
  const auto transientFailedResult = runAwaitable(makeFiles(transientFailedDriver).stat("/x"));
  REQUIRE_FALSE(transientFailedResult);
  CHECK(std::get<Failed>(transientFailedResult.error()).transient == true);

  const Driver nonTransientProviderDriver = failingDriver(
      Json{{"_tag", "WorkspaceDriver.Error"}, {"message", "permanent"}, {"cause", errorJson("bad")}}, "permanent");
  const auto nonTransientResult = runAwaitable(makeFiles(nonTransientProviderDriver).stat("/x"));
  REQUIRE_FALSE(nonTransientResult);
  CHECK_FALSE(std::get<Failed>(nonTransientResult.error()).transient.has_value());

  const auto spawnResult = runAwaitable(failing.spawner->spawn(lazycode::platform::Command{"echo", {"hi"}, {}}));
  REQUIRE_FALSE(spawnResult);
  CHECK(spawnResult.error().find("failed to connect") != std::string::npos);
}

TEST_CASE("defaults non-local drivers to path.posix", "[environment-driver]") {
  MemoryDriver memory;
  Interface remote = make("remote", memoryDriver(memory));
  CHECK_FALSE(remote.local);
  CHECK(remote.path == PathFlavor(false));

  Driver winDriver;
  DriverOptions winOptions;
  winOptions.path = PathFlavor(true);
  winDriver.options = winOptions;
  Interface winRemote = make("win-remote", std::move(winDriver));
  CHECK(winRemote.path == PathFlavor(true));

  MemoryDriver localMemory;
  Options localOptions;
  localOptions.local = true;
  Interface localEnv = make("local-test", memoryDriver(localMemory), localOptions);
  CHECK(localEnv.local);
  CHECK(localEnv.path == PathFlavor(false));
}

TEST_CASE("omits local and search capabilities on a bare host environment", "[environment-driver]") {
  Interface env = bare();
  CHECK_FALSE(env.local);
  CHECK_FALSE(env.available);
  CHECK(env.path == PathFlavor(false));
  CHECK_FALSE(static_cast<bool>(env.rg));
  CHECK_FALSE(static_cast<bool>(env.home));
}

TEST_CASE("always resolves path in Environment.make and omits rg and home on Environment.unavailable",
          "[environment-driver]") {
  MemoryDriver memory;
  Interface defaultEnv = make("default", memoryDriver(memory));
  CHECK(defaultEnv.path == PathFlavor(false));

  MemoryDriver localMemory;
  Options localOptions;
  localOptions.local = true;
  Interface localEnv = make("local", memoryDriver(localMemory), localOptions);
  CHECK(localEnv.path == PathFlavor(false));

  MemoryDriver posixMemory;
  Options posixOptions;
  posixOptions.path = PathFlavor(false);
  Interface posixEnv = make("posix", memoryDriver(posixMemory), posixOptions);
  CHECK(posixEnv.path == PathFlavor(false));

  MemoryDriver wrkMemory;
  Interface wrkDefault = workspace("wrk_path", memoryDriver(wrkMemory));
  CHECK(wrkDefault.path == PathFlavor(false));
  REQUIRE(wrkDefault.shell.has_value());
  CHECK(*wrkDefault.shell == "sh");
  CHECK(static_cast<bool>(wrkDefault.rg));

  Driver customDriver;
  DriverOptions customOptions;
  customOptions.shell = std::string("/bin/dash");
  customOptions.rg = std::function<Result<std::string, Json>()>();
  customDriver.options = customOptions;
  Interface wrkCustom = workspace("wrk_custom", std::move(customDriver));
  REQUIRE(wrkCustom.shell.has_value());
  CHECK(*wrkCustom.shell == "/bin/dash");
  CHECK_FALSE(static_cast<bool>(wrkCustom.rg));

  Driver defaultShellDriver;
  DriverOptions defaultShellOptions;
  defaultShellDriver.options = defaultShellOptions;
  Interface wrkDefaultShell = workspace("wrk_default_shell", std::move(defaultShellDriver));
  REQUIRE(wrkDefaultShell.shell.has_value());
  CHECK(*wrkDefaultShell.shell == "sh");

  Interface gone = unavailable("gone", "gone");
  CHECK_FALSE(gone.available);
  CHECK(gone.path == PathFlavor(false));
  CHECK_FALSE(static_cast<bool>(gone.rg));
  CHECK_FALSE(static_cast<bool>(gone.home));
}

TEST_CASE("classifies direct and wrapped transient link failures recursively", "[environment-driver]") {
  const LinkClosedCause closed;
  const Json closedJson{{"_tag", "Link.Closed"}};
  const wsp::ProviderError wrapped{"dropped", std::optional<Json>(closedJson)};
  const wsp::ProviderError nested{
      "outer",
      Json{{"_tag", "WorkspaceDriver.Error"}, {"message", "dropped"}, {"cause", closedJson}},
  };
  const Failed transientFailed{"/a", closedJson, true};
  const wsp::ProviderError wrappedTransientFailed{"outer", failedJson(true)};
  const Failed nonTransientFailed{"/a", errorJson("EACCES"), std::nullopt};
  const wsp::ProviderError nonTransientProvider{"auth", errorJson("invalid token")};

  CHECK(isTransientLinkFailure(closed));
  CHECK(isTransientLinkFailure(wrapped));
  CHECK(isTransientLinkFailure(nested));
  CHECK(isTransientLinkFailure(transientFailed));
  CHECK(isTransientLinkFailure(wrappedTransientFailed));
  CHECK_FALSE(isTransientLinkFailure(nonTransientFailed));
  CHECK_FALSE(isTransientLinkFailure(nonTransientProvider));
  CHECK_FALSE(isTransientLinkFailure(errorJson("boom")));
  CHECK_FALSE(isTransientLinkFailure(nullptr));
}

TEST_CASE("lazy spawnToFile reports acquire failures and keeps the backend lease until callbacks finish",
          "[environment-driver]") {
  const Driver failing = failingDriver(errorJson("offline"), "failed to connect");
  REQUIRE(static_cast<bool>(failing.spawnToFile));
  SpawnToFileInput input;
  input.command = "echo";
  input.args = {"hello"};
  input.outputFile = "/tmp/out";
  const auto failed = runAwaitable((*failing.spawnToFile)(input));
  REQUIRE_FALSE(failed);
  CHECK(failed.error().module == "TestDriver");
  CHECK(failed.error().method == "spawn");
  CHECK(failed.error().message() == "failed to connect");

  auto events = std::make_shared<std::vector<std::string>>();
  AcquireDriver acquire = [events]() -> asio::awaitable<Result<AcquiredDriver, Json>> {
    events->push_back("acquire");
    AcquiredDriver acquired;
    acquired.driver.spawnToFile = [](SpawnToFileInput) -> asio::awaitable<Result<SpawnedFileProcess, SpawnToFileError>> {
      SpawnedFileProcess process;
      process.pid = 42;
      process.exit = []() -> asio::awaitable<Result<SpawnedFileExit, SpawnToFileError>> {
        SpawnedFileExit exit;
        exit.code = 0;
        co_return Result<SpawnedFileExit, SpawnToFileError>::ok(exit);
      };
      process.kill = [](const std::string &) -> Result<void, SpawnToFileError> {
        return Result<void, SpawnToFileError>::ok();
      };
      co_return Result<SpawnedFileProcess, SpawnToFileError>::ok(std::move(process));
    };
    acquired.release = [events] { events->push_back("release"); };
    co_return Result<AcquiredDriver, Json>::ok(std::move(acquired));
  };
  LazyOptions lazyOptions;
  lazyOptions.module = "TestDriver";
  lazyOptions.spawnDescription = "failed to connect";
  Driver driver = lazy(std::move(acquire), std::move(lazyOptions));
  REQUIRE(static_cast<bool>(driver.spawnToFile));

  const std::vector<std::string> acquiredOnly{"acquire"};
  {
    auto spawned = runAwaitable((*driver.spawnToFile)(input));
    REQUIRE(spawned);
    CHECK(spawned.value().pid == 42);
    CHECK(*events == acquiredOnly);
    const auto exit = runAwaitable(spawned.value().exit());
    REQUIRE(exit);
    CHECK(exit.value().code == 0);
    REQUIRE(spawned.value().kill("SIGTERM"));
    CHECK(*events == acquiredOnly);
  }
  const std::vector<std::string> released{"acquire", "release"};
  CHECK(*events == released);
}

TEST_CASE("unavailable environments fail files, spawn and spawnToFile loudly with the cause message",
          "[environment-driver]") {
  Interface gone = unavailable("gone", "the sandbox is gone");
  CHECK(gone.available == false);
  CHECK(gone.local == false);
  REQUIRE(gone.shell.has_value());
  CHECK(*gone.shell == "sh");

  const auto stat = runAwaitable(gone.files.stat("/x"));
  REQUIRE_FALSE(stat);
  const auto &failed = std::get<Failed>(stat.error());
  CHECK(failed.path == "/x");
  CHECK(failed.cause.value("message", std::string{}) == "the sandbox is gone");
  CHECK_FALSE(failed.transient.has_value());

  const auto spawn = runAwaitable(gone.spawner->spawn(lazycode::platform::Command{"echo", {}, {}}));
  REQUIRE_FALSE(spawn);
  CHECK(spawn.error() == "the sandbox is gone");

  SpawnToFileInput input;
  input.command = "echo";
  input.outputFile = "/tmp/out";
  const auto spawnToFile = runAwaitable(gone.spawnToFile(input));
  REQUIRE_FALSE(spawnToFile);
  CHECK(spawnToFile.error().module == "Environment");
  CHECK(spawnToFile.error().method == "spawn");
  CHECK(spawnToFile.error().description == "the sandbox is gone");
}
