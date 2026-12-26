#include "schema/config_session_search_plugin.hpp"

#include <algorithm>
#include <utility>

namespace lazycode::schema::config_session_search_plugin {

Plugin::Plugin(Enabled enabled, Start start) : enabled_(std::move(enabled)), start_(std::move(start)) {}

bool Plugin::affects(const std::vector<std::string> &keys) {
  return std::find(keys.begin(), keys.end(), FLAG) != keys.end();
}

void Plugin::apply() {
  if (enabled_()) start_();
}

void Plugin::onChanges(const std::vector<std::string> &keys) {
  if (!affects(keys)) return;
  apply();
}

}  // namespace lazycode::schema::config_session_search_plugin
