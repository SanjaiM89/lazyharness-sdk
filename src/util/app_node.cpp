#include "util/app_node.hpp"

namespace lazycode::util::app_node {

const layer_node::Tags &tags() {
  static const layer_node::Tags value = layer_node::tags({
      {"location", {"global"}},
      {"global", {}},
  });
  return value;
}

layer_node::Graph makeGlobalNode(const layer_node::ProviderInput &input) {
  return tags().make("global", input);
}

layer_node::Graph makeLocationNode(const layer_node::ProviderInput &input) {
  return tags().make("location", input);
}

}  // namespace lazycode::util::app_node
