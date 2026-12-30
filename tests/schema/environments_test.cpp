#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "schema/environment_memory.hpp"
#include "schema/environments.hpp"
#include "schema/workspace.hpp"
#include "../support/awaitable.hpp"

using namespace lazycode::schema::environments;
using lazycode::Result;
using lazycode::schema::Json;
using lazycode::schema::environment::Driver;
using lazycode::schema::environment::AcquiredDriver;
using lazycode::schema::environment::AcquireDriver;
using lazycode::schema::environment::DriverOptions;
using lazycode::schema::environment::Failed;
using lazycode::schema::environment::Files;
using lazycode::schema::environment::Interface;
using lazycode::schema::environment::LazyOptions;
using lazycode::schema::environment::MemoryDriver;
using lazycode::schema::environment::SpawnToFileInput;

namespace {

std::vector<std::uint8_t> bytes(std::string_view value) {
  std::vector<std::uint8_t> out;
  out.reserve(value.size());
  for (const char c : value) out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(c)));
  return out;
}

Driver simpleDriver(MemoryDriver &memory) {
  Driver driver;
  driver.overrides = memory.files();
  return driver;
}

Interface machineEnvironment(const std::string &id, MemoryDriver &memory) {
  return lazycode::schema::environment::make(id, simpleDriver(memory));
}

}  // namespace

TEST_CASE("Environments dispatch resolves local, lazy workspace and machine sources", "[environments-helpers]") {
  Source source;
  source.hostAvailable = true;
  CHECK(local(source).id == "local");
  CHECK(local(source).local);
  CHECK(local(source).available);

  source.hostAvailable = false;
  CHECK(local(source).id == "local");
  CHECK_FALSE(local(source).local);
  CHECK_FALSE(local(source).available);
  CHECK(local(source).path == lazycode::util::media::PathFlavor(false));

  auto events = std::make_shared<std::vector<std::string>>();
  MemoryDriver memory;
  Files memoryFiles = memory.files();
  source.connectWorkspace = [events, memoryFiles](const std::string &id) {
    events->push_back("connect:" + id);
    AcquireDriver acquire = [events, memoryFiles]() -> asio::awaitable<Result<AcquiredDriver, Json>> {
      events->push_back("acquire");
      AcquiredDriver acquired;
      acquired.driver.overrides = memoryFiles;
      acquired.release = [events] { events->push_back("release"); };
      co_return Result<AcquiredDriver, Json>::ok(std::move(acquired));
    };
    LazyOptions options;
    options.module = "EnvironmentsTest";
    options.spawnDescription = "connect failed";
    return lazycode::schema::environment::lazy(std::move(acquire), std::move(options));
  };
  source.workspaceExists = [events](const std::string &id) {
    events->push_back("exists:" + id);
    return true;
  };
  source.workspaceConnected = [events](const std::string &id) {
    events->push_back("connected:" + id);
    return false;
  };

  Interface workspaceEnv = get(source, "wrk_lazy");
  CHECK(workspaceEnv.id == "wrk_lazy");
  CHECK_FALSE(workspaceEnv.local);
  CHECK(workspaceEnv.available);
  CHECK(workspaceEnv.path == lazycode::util::media::PathFlavor(false));
  REQUIRE(workspaceEnv.shell.has_value());
  CHECK(*workspaceEnv.shell == "sh");
  const std::vector<std::string> afterGet{"connect:wrk_lazy"};
  CHECK(*events == afterGet);

  REQUIRE(runAwaitable(workspaceEnv.files.write("/hello.txt", bytes("world"))));
  const std::vector<std::string> afterWrite{"connect:wrk_lazy", "acquire", "release"};
  CHECK(*events == afterWrite);

  Source missingMachine;
  missingMachine.machineGet = [](const std::string &id) -> Result<Interface, lazycode::schema::environment_path::NotFound> {
    return Result<Interface, lazycode::schema::environment_path::NotFound>::err(
        lazycode::schema::environment_path::NotFound{id});
  };
  Interface removed = get(missingMachine, "ghost");
  CHECK(removed.id == "ghost");
  CHECK_FALSE(removed.local);
  CHECK_FALSE(removed.available);
  CHECK(removed.path == lazycode::util::media::PathFlavor(false));
  REQUIRE(removed.shell.has_value());
  CHECK(*removed.shell == "sh");
  CHECK_FALSE(static_cast<bool>(removed.rg));

  const auto stat = runAwaitable(removed.files.stat("/x"));
  REQUIRE_FALSE(stat);
  const auto &failed = std::get<Failed>(stat.error());
  CHECK(failed.path == "/x");
  CHECK(failed.cause.value("_tag", std::string{}) == "Machines.NotFound");
  CHECK(failed.cause.value("machine", std::string{}) == "ghost");
  CHECK_FALSE(failed.transient.has_value());

  const auto spawn = runAwaitable(removed.spawner->spawn(lazycode::platform::Command{"echo", {}, {}}));
  REQUIRE_FALSE(spawn);
  CHECK(spawn.error() == "No machine named \"ghost\".");
}

TEST_CASE("Environments lookup is strict and never connects a missing workspace", "[environments-helpers]") {
  auto connects = std::make_shared<std::vector<std::string>>();
  Source source;
  source.connectWorkspace = [connects](const std::string &id) {
    connects->push_back(id);
    return Driver{};
  };
  source.workspaceExists = [](const std::string &id) { return id == "wrk_present"; };

  auto localResult = lookup(source, "local");
  REQUIRE(localResult);
  CHECK(localResult.value().id == "local");
  CHECK(localResult.value().local);

  const auto missingWorkspace = lookup(source, "wrk_missing");
  REQUIRE_FALSE(missingWorkspace);
  const auto *workspaceMissing = std::get_if<lazycode::schema::workspace::NotFound>(&missingWorkspace.error());
  REQUIRE(workspaceMissing != nullptr);
  CHECK(workspaceMissing->workspaceID == "wrk_missing");
  CHECK(workspaceMissing->message() == "No workspace named \"wrk_missing\".");
  CHECK(connects->empty());

  const auto presentWorkspace = lookup(source, "wrk_present");
  REQUIRE(presentWorkspace);
  CHECK(presentWorkspace.value().id == "wrk_present");
  CHECK_FALSE(presentWorkspace.value().local);
  CHECK(*connects == std::vector<std::string>{"wrk_present"});

  MemoryDriver memory;
  Source machines;
  machines.machineGet = [memory](const std::string &id) mutable -> Result<Interface, lazycode::schema::environment_path::NotFound> {
    if (id == "gpu") return Result<Interface, lazycode::schema::environment_path::NotFound>::ok(machineEnvironment(id, memory));
    return Result<Interface, lazycode::schema::environment_path::NotFound>::err(
        lazycode::schema::environment_path::NotFound{id});
  };

  const auto known = lookup(machines, "gpu");
  REQUIRE(known);
  CHECK(known.value().id == "gpu");
  const auto unknown = lookup(machines, "ghost");
  REQUIRE_FALSE(unknown);
  const auto *machineMissing = std::get_if<lazycode::schema::environment_path::NotFound>(&unknown.error());
  REQUIRE(machineMissing != nullptr);
  CHECK(machineMissing->machine == "ghost");
  CHECK(machineMissing->message() == "No machine named \"ghost\".");
}

TEST_CASE("Environments reports known prefixes and availability without waking sandboxes", "[environments-helpers]") {
  auto calls = std::make_shared<std::vector<std::string>>();
  MemoryDriver memory;
  Source source;
  source.connectWorkspace = [calls](const std::string &id) {
    calls->push_back("connect:" + id);
    return Driver{};
  };
  source.workspaceExists = [calls](const std::string &id) {
    calls->push_back("exists:" + id);
    return id == "wrk_cold" || id == "wrk_warm";
  };
  source.workspaceConnected = [calls](const std::string &id) {
    calls->push_back("connected:" + id);
    return id == "wrk_warm";
  };
  source.machineGet = [memory](const std::string &id) mutable -> Result<Interface, lazycode::schema::environment_path::NotFound> {
    if (id == "gpu") return Result<Interface, lazycode::schema::environment_path::NotFound>::ok(machineEnvironment(id, memory));
    return Result<Interface, lazycode::schema::environment_path::NotFound>::err(
        lazycode::schema::environment_path::NotFound{id});
  };
  source.machineReady = [](const std::string &id) -> Result<void, Json> {
    if (id == "gpu") return Result<void, Json>::ok();
    if (id == "offline") return Result<void, Json>::err(Json{{"_tag", "Machine.NotSent"}, {"message", "offline"}});
    return Result<void, Json>::err(Json{{"_tag", "Machines.NotFound"}, {"machine", id}});
  };

  CHECK(has(source, "local"));
  CHECK(has(source, "wrk_cold"));
  CHECK_FALSE(has(source, "wrk_missing"));
  CHECK(has(source, "gpu"));
  CHECK_FALSE(has(source, "ghost"));

  auto localAvailability = availability(source, "local");
  CHECK(localAvailability.tag == lazycode::schema::environment::Availability::Tag::ready);

  auto warmAvailability = availability(source, "wrk_warm");
  CHECK(warmAvailability.tag == lazycode::schema::environment::Availability::Tag::ready);

  auto coldAvailability = availability(source, "wrk_cold");
  CHECK(coldAvailability.tag == lazycode::schema::environment::Availability::Tag::cold);

  auto missingAvailability = availability(source, "wrk_missing");
  CHECK(missingAvailability.tag == lazycode::schema::environment::Availability::Tag::unavailable);
  CHECK(missingAvailability.error == "No workspace named \"wrk_missing\".");

  auto readyMachine = availability(source, "gpu");
  CHECK(readyMachine.tag == lazycode::schema::environment::Availability::Tag::ready);

  auto offlineMachine = availability(source, "offline");
  CHECK(offlineMachine.tag == lazycode::schema::environment::Availability::Tag::unavailable);
  CHECK(offlineMachine.error == "offline");

  auto missingMachine = availability(source, "ghost");
  CHECK(missingMachine.tag == lazycode::schema::environment::Availability::Tag::unavailable);
  CHECK(missingMachine.error == "No machine named \"ghost\".");

  for (const auto &call : *calls) CHECK(call.rfind("connect:", 0) != 0);
}
