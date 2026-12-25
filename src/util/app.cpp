#include "util/app.hpp"

#include <memory>
#include <typeindex>

#include "util/app_node.hpp"

namespace lazycode::util::app {

Info make(const Input &input) {
  Info out;
  out.name = input.name.value_or("opencode");
  out.version = input.version.value_or("unknown");
  out.channel = input.channel.value_or("unknown");
  return out;
}

std::string useragent(const Info &app) {
  return "opencode/" + app.channel + "/" + app.version + "/" + app.name;
}

layer_node::Layer layer(const Input &input) {
  const Info info = make(input);
  layer_node::Layer out;
  out.build = [info](layer_node::Context &context) {
    context.set(std::make_shared<Info>(info));
  };
  return out;
}

layer_node::Graph configured(const Input &input) {
  layer_node::ProviderInput provider;
  provider.service = std::type_index(typeid(Info));
  provider.name = "App";
  provider.layer = layer(input);
  return app_node::makeGlobalNode(provider);
}

const layer_node::Graph &node() {
  static const layer_node::Graph value = configured();
  return value;
}

}  // namespace lazycode::util::app
