#include "util/app_node_platform.hpp"

#include <memory>
#include <utility>

#include "util/app_node.hpp"

namespace lazycode::util::app_node_platform {

namespace {

layer_node::ProviderInput providerInput(std::type_index service, std::string name, layer_node::Layer layer,
                                        std::vector<layer_node::Graph> deps = {}) {
  layer_node::ProviderInput input;
  input.service = service;
  input.name = std::move(name);
  input.layer = std::move(layer);
  input.deps = std::move(deps);
  return input;
}

layer_node::Layer valueLayer(std::function<void(layer_node::Context &)> build) {
  layer_node::Layer layer;
  layer.build = std::move(build);
  return layer;
}

}  // namespace

layer_node::Layer fetchLayer(std::optional<Fetch> fetch) {
  return valueLayer([fetch = std::move(fetch)](layer_node::Context &context) {
    Fetch value;
    if (fetch) {
      value = *fetch;
    } else {
      // Upstream yields FetchHttpClient.Fetch from the environment; here the
      // embedder puts it in the graph or the host context.
      auto existing = context.get<Fetch>();
      if (!existing) throw std::runtime_error("Fetch service is not available");
      value = *existing;
    }
    context.set(std::make_shared<Fetch>(std::move(value)));
  });
}

layer_node::Graph filesystem() {
  static const layer_node::Graph value = app_node::makeGlobalNode(providerInput(
      std::type_index(typeid(FileSystem)), "FileSystem.FileSystem", valueLayer([](layer_node::Context &context) {
        context.set(std::make_shared<FileSystem>());
      })));
  return value;
}

layer_node::Graph path() {
  static const layer_node::Graph value = app_node::makeGlobalNode(providerInput(
      std::type_index(typeid(Path)), "Path.Path", valueLayer([](layer_node::Context &context) {
        context.set(std::make_shared<Path>());
      })));
  return value;
}

layer_node::Graph httpFetch() {
  static const layer_node::Graph value = app_node::makeGlobalNode(
      providerInput(std::type_index(typeid(Fetch)), "FetchHttpClient.Fetch", fetchLayer()));
  return value;
}

layer_node::Graph httpClient() {
  static const layer_node::Graph value = app_node::makeGlobalNode(
      providerInput(std::type_index(typeid(HttpClient)), "HttpClient.HttpClient",
                    valueLayer([](layer_node::Context &context) {
                      auto fetch = context.get<Fetch>();
                      if (!fetch) throw std::runtime_error("Fetch service is not available");
                      context.set(std::make_shared<HttpClient>(HttpClient{*fetch}));
                    }),
                    {httpFetch()}));
  return value;
}

}  // namespace lazycode::util::app_node_platform
