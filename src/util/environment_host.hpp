#pragma once

#include <string>
#include <string_view>

#include "util/layer_node.hpp"

namespace lazycode::util::environment_host {

// True when the server host itself has a local execution plane: OS process
// spawning and the host filesystem.
struct Interface {
  bool available = true;

  bool operator==(const Interface &) const = default;
};

// The typed PlatformError returned by hosts without a local execution plane.
struct SpawnError {
  static constexpr std::string_view tag = "PlatformError";

  std::string module = "Environment";
  std::string method = "spawn";
  std::string description =
      "This location has no execution plane: no workspace is attached and the host cannot spawn processes";

  std::string message() const;

  bool operator==(const SpawnError &) const = default;
};

struct UnavailableSpawner {
  SpawnError spawn() const;
};

// A spawner whose every spawn fails with the typed location error.
UnavailableSpawner unavailableSpawner();

// Explicit host value for environments without a local execution plane, such
// as Cloudflare workerd.
Interface unavailableLayer();

// The global node providing local execution plane availability.
const layer_node::Graph &node();

}  // namespace lazycode::util::environment_host
