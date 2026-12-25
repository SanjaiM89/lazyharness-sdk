#pragma once

#include <vector>

#include "schema/plugin_generation.hpp"

namespace lazycode::schema::plugin_instance_store {

using Generation = plugin_generation::Generation;
using List = std::vector<Generation>;

// Holds the immutable plugins one instance is born with. The service exposes
// `all()` in the original list order; duplicate IDs are rejected.
class Store {
 public:
  const List &all() const { return plugins_; }

 private:
  friend Store bound(const List &plugins);
  explicit Store(List plugins) : plugins_(std::move(plugins)) {}
  List plugins_;
};

// Validates unique plugin IDs, stamps the constant "instance" revision and the
// SDK source onto every plugin, and returns the resulting service.
Store bound(const List &plugins);

}  // namespace lazycode::schema::plugin_instance_store
