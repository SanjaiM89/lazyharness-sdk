#pragma once

#include <functional>
#include <string>

#include "schema/environment_driver.hpp"
#include "util/layer_node.hpp"

namespace lazycode::schema::environment::workspace_connector {

// A per-operation driver for a workspace sandbox. It never wakes or provisions
// the workspace here.
struct Interface {
  std::function<Driver(const std::string &)> connect;
};

// The default fail-closed connector for hosts and tests without workspaces:
// every operation in a workspace placement fails instead of reaching the host.
Interface failClosed();

// The global node providing the default fail-closed connector.
const util::layer_node::Graph &node();

}  // namespace lazycode::schema::environment::workspace_connector
