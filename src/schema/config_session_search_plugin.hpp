#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::schema::config_session_search_plugin {

inline constexpr std::string_view PLUGIN_ID = "opencode.config.session-search";
inline constexpr std::string_view FLAG = "sqlite_fts";

// Ports ConfigSessionSearchPlugin.Plugin. The plugin starts the session search
// build whenever it applies while the `sqlite_fts` flag is enabled: once at
// load, and after every flag-change batch that includes `sqlite_fts`. Other
// flag changes are ignored. Upstream's build start is a latch, so later
// enabled applies do not repeat the work.
class Plugin {
 public:
  using Enabled = std::function<bool()>;
  using Start = std::function<void()>;

  Plugin(Enabled enabled, Start start);

  // Applies the current flag state, starting the build when enabled. Call once
  // when the plugin loads and after subscribing to flag changes.
  void apply();

  // Handles one published Flag.changes batch. A batch not naming sqlite_fts is
  // ignored; otherwise the plugin applies the current flag state.
  void onChanges(const std::vector<std::string> &keys);

  // Whether a Flag.changes batch names sqlite_fts.
  static bool affects(const std::vector<std::string> &keys);

 private:
  Enabled enabled_;
  Start start_;
};

}  // namespace lazycode::schema::config_session_search_plugin
