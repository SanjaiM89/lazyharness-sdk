#pragma once

#include <optional>
#include <string>

#include "schema/plugin.hpp"

namespace lazycode::schema::plugin_generation {

// One loaded plugin generation: the plugin definition's identity plus the
// registry metadata (revision, source, features, GUI descriptor). The Effect
// plugin callback payload is not modeled until the plugin host runtime exists.
struct Generation {
  std::string id;
  std::string revision;
  std::optional<plugin::Source> source;
  std::optional<plugin::Features> features;
  std::optional<plugin::GuiBundle> gui;

  bool operator==(const Generation &) const = default;
};

}  // namespace lazycode::schema::plugin_generation
