#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <memory>
#include <string>
#include <variant>

#include "schema/environment_exec_defaults.hpp"
#include "schema/environment_index.hpp"
#include "schema/environment_workspace_connector.hpp"
#include "util/layer_node.hpp"
#include "../support/awaitable.hpp"

using namespace lazycode::schema::environment;
using lazycode::Result;
using lazycode::schema::Json;

TEST_CASE("WorkspaceConnector fails closed for every workspace operation", "[environment-workspace-connector]") {
  workspace_connector::Interface connector = workspace_connector::failClosed();
  REQUIRE(static_cast<bool>(connector.connect));
  Driver driver = connector.connect("wrk_missing");
  CHECK_FALSE(driver.options.has_value());
  REQUIRE(static_cast<bool>(driver.spawnToFile));

  Interface env = workspace("wrk_missing", driver);
  const std::string message = "This host has no workspaces to connect wrk_missing";
  CHECK_FALSE(env.local);
  REQUIRE(env.shell.has_value());
  CHECK(*env.shell == "sh");
  CHECK(static_cast<bool>(env.rg));

  const auto stat = runAwaitable(env.files.stat("/workspace"));
  REQUIRE_FALSE(stat);
  const auto &failed = std::get<Failed>(stat.error());
  CHECK(failed.path == "/workspace");
  CHECK(failed.cause.value("name", std::string{}) == "Error");
  CHECK(failed.cause.value("message", std::string{}) == message);
  CHECK_FALSE(failed.transient.has_value());

  const auto spawn = runAwaitable(env.spawner->spawn(lazycode::platform::Command{"echo", {}, {}}));
  REQUIRE_FALSE(spawn);
  CHECK(spawn.error() == message);

  SpawnToFileInput input;
  input.command = "echo";
  input.outputFile = "/tmp/out";
  const auto spawnToFile = runAwaitable(env.spawnToFile(input));
  REQUIRE_FALSE(spawnToFile);
  CHECK(spawnToFile.error().module == "WorkspaceConnector");
  CHECK(spawnToFile.error().method == "spawn");
  CHECK(spawnToFile.error().description == message);
}

TEST_CASE("WorkspaceConnector global node provides the fail-closed connector", "[environment-workspace-connector]") {
  REQUIRE(workspace_connector::node().isNode);
  const lazycode::util::layer_node::Layer layer = lazycode::util::layer_node::compile(workspace_connector::node());
  lazycode::util::layer_node::Context context;
  REQUIRE(layer.build);
  layer.build(context);
  auto service = context.get<workspace_connector::Interface>();
  REQUIRE(service);
  REQUIRE(static_cast<bool>(service->connect));
  Driver driver = service->connect("wrk_node");
  Files files = makeFiles(driver);
  const auto result = runAwaitable(files.stat("/x"));
  REQUIRE_FALSE(result);
  CHECK(std::get<Failed>(result.error()).cause.value("message", std::string{}) ==
        "This host has no workspaces to connect wrk_node");
}
