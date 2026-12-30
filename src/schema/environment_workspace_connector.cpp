#include "schema/environment_workspace_connector.hpp"

#include <memory>
#include <string>
#include <typeindex>
#include <utility>

#include "util/app_node.hpp"

namespace lazycode::schema::environment::workspace_connector {

namespace {

Driver failClosedDriver(const std::string &workspaceID) {
  const std::string message = "This host has no workspaces to connect " + workspaceID;
  const Json cause{{"name", "Error"}, {"message", message}};
  AcquireDriver acquire = [cause]() -> asio::awaitable<Result<AcquiredDriver, Json>> {
    co_return Result<AcquiredDriver, Json>::err(cause);
  };
  LazyOptions options;
  options.module = "WorkspaceConnector";
  options.spawnDescription = message;
  return lazy(std::move(acquire), std::move(options));
}

}  // namespace

Interface failClosed() {
  return Interface{.connect = [](const std::string &workspaceID) { return failClosedDriver(workspaceID); }};
}

const util::layer_node::Graph &node() {
  static const util::layer_node::Graph value = [] {
    util::layer_node::Layer layer;
    layer.build = [](util::layer_node::Context &context) {
      context.set(std::make_shared<Interface>(failClosed()));
    };
    util::layer_node::ProviderInput provider;
    provider.service = std::type_index(typeid(Interface));
    provider.name = "WorkspaceConnector";
    provider.layer = std::move(layer);
    return util::app_node::makeGlobalNode(provider);
  }();
  return value;
}

}  // namespace lazycode::schema::environment::workspace_connector
