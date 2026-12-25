#include "util/environment_host.hpp"

#include <memory>
#include <typeindex>

#include "util/app_node.hpp"

namespace lazycode::util::environment_host {

std::string SpawnError::message() const { return description; }

SpawnError UnavailableSpawner::spawn() const { return SpawnError{}; }

UnavailableSpawner unavailableSpawner() { return UnavailableSpawner{}; }

Interface unavailableLayer() { return Interface{.available = false}; }

const layer_node::Graph &node() {
  static const layer_node::Graph value = [] {
    layer_node::Layer layer;
    layer.build = [](layer_node::Context &context) {
      context.set(std::make_shared<Interface>(Interface{.available = true}));
    };
    layer_node::ProviderInput provider;
    provider.service = std::type_index(typeid(Interface));
    provider.name = "EnvironmentHost";
    provider.layer = std::move(layer);
    return app_node::makeGlobalNode(provider);
  }();
  return value;
}

}  // namespace lazycode::util::environment_host
