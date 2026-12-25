#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "schema/event.hpp"
#include "schema/plugin_generation.hpp"

namespace lazycode::schema::plugin_sdk_store {

using Generation = plugin_generation::Generation;
using List = std::vector<Generation>;

// The unlocated host update published after every SDK plugin registration.
const event::Definition &Updated();

// The host-global plugin store: each registration replaces the generation for
// its plugin ID in insertion order, assigns the next numeric revision, stamps
// the SDK source, and publishes Updated through the injected callback.
class Store {
 public:
  using Publish = std::function<void()>;

  explicit Store(Publish publish = {});

  void registerPlugin(const Generation &plugin);
  List all() const;

 private:
  Publish publish_;
  std::vector<std::pair<std::string, Generation>> plugins_;
  long long revision_ = 0;
};

}  // namespace lazycode::schema::plugin_sdk_store
