#include "schema/plugin_sdk_store.hpp"

namespace lazycode::schema::plugin_sdk_store {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "sdk.plugin.updated"});
  return definition;
}

Store::Store(Publish publish) : publish_(std::move(publish)) {}

void Store::registerPlugin(const Generation &plugin) {
  Generation stamped = plugin;
  stamped.revision = std::to_string(++revision_);
  stamped.source = plugin::Sdk{};

  bool replaced = false;
  for (auto &entry : plugins_) {
    if (entry.first == plugin.id) {
      entry.second = std::move(stamped);
      replaced = true;
      break;
    }
  }
  if (!replaced) plugins_.emplace_back(plugin.id, std::move(stamped));

  if (publish_) publish_();
}

List Store::all() const {
  List result;
  result.reserve(plugins_.size());
  for (const auto &entry : plugins_) result.push_back(entry.second);
  return result;
}

}  // namespace lazycode::schema::plugin_sdk_store
