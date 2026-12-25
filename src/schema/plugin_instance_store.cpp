#include "schema/plugin_instance_store.hpp"

#include <stdexcept>
#include <string>

namespace lazycode::schema::plugin_instance_store {

Store bound(const List &plugins) {
  std::vector<std::string> duplicates;
  for (std::size_t index = 0; index < plugins.size(); ++index) {
    bool seen = false;
    for (std::size_t earlier = 0; earlier < index; ++earlier) {
      if (plugins[earlier].id == plugins[index].id) {
        seen = true;
        break;
      }
    }
    if (seen) duplicates.push_back(plugins[index].id);
  }
  if (!duplicates.empty()) {
    std::string message = "duplicate instance plugin ids: ";
    for (std::size_t i = 0; i < duplicates.size(); ++i) {
      if (i > 0) message += ", ";
      message += duplicates[i];
    }
    throw std::runtime_error(message);
  }

  List stamped;
  stamped.reserve(plugins.size());
  for (const auto &plugin : plugins) {
    Generation generation = plugin;
    generation.revision = "instance";
    generation.source = plugin::Sdk{};
    stamped.push_back(std::move(generation));
  }
  return Store(std::move(stamped));
}

}  // namespace lazycode::schema::plugin_instance_store
