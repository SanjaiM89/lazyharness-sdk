#pragma once

#include "util/layer_node.hpp"

namespace lazycode::util::app_node {

// The composition tags: a location graph may reach global nodes, a global
// graph only global ones.
const layer_node::Tags &tags();

// A graph whose root is built once for the process.
using GlobalGraph = layer_node::Graph;
// A graph built per location on top of the global host.
using LocationGraph = layer_node::Graph;

layer_node::Graph makeGlobalNode(const layer_node::ProviderInput &input);
layer_node::Graph makeLocationNode(const layer_node::ProviderInput &input);

}  // namespace lazycode::util::app_node
