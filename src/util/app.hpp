#pragma once

#include <optional>
#include <string>

#include "util/layer_node.hpp"

namespace lazycode::util::app {

struct Info {
  std::string name = "opencode";
  std::string version = "unknown";
  std::string channel = "unknown";

  bool operator==(const Info &) const = default;
};

struct Input {
  std::optional<std::string> name;
  std::optional<std::string> version;
  std::optional<std::string> channel;
};

Info make(const Input &input = {});
std::string useragent(const Info &app);

// A layer that provides Info as the app service.
layer_node::Layer layer(const Input &input = {});
// A global provider node for the app service.
layer_node::Graph configured(const Input &input = {});
// The global app node built with default metadata.
const layer_node::Graph &node();

}  // namespace lazycode::util::app
