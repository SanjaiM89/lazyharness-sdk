#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "schema/config.hpp"
#include "schema/config/flag_store.hpp"
#include "schema/config_session_search_plugin.hpp"

using namespace lazycode::schema::config;
using lazycode::schema::config::flag_store::Store;
using lazycode::schema::config_session_search_plugin::Plugin;

namespace {

Entry document(std::map<std::string, std::optional<bool>> flags = {},
               std::optional<int64_t> subagentDepth = std::nullopt) {
  experimental::Info experimental;
  experimental.flags = std::move(flags);
  experimental.subagent_depth = subagentDepth;
  Info info;
  info.experimental = std::move(experimental);
  return Document{std::nullopt, std::move(info)};
}

std::vector<Entry> documents(bool sqliteFts) { return {document({{"sqlite_fts", sqliteFts}})}; }

// Connects the plugin to Store the way the Flag service's change stream does
// upstream: refresh publishes a batch only when an enabled state flips.
struct Harness {
  std::vector<Entry> entries;
  int starts = 0;
  std::optional<Plugin> plugin;
  Store flags;

  explicit Harness(std::vector<Entry> initial)
      : entries(std::move(initial)),
        flags("latest", std::nullopt, entries, [this](const std::vector<std::string> &keys) {
          if (plugin) plugin->onChanges(keys);
        }) {
    plugin.emplace([this]() { return flags.current().at("sqlite_fts").enabled; }, [this]() { ++starts; });
  }

  void load() { plugin->apply(); }

  void setEntries(std::vector<Entry> next) {
    entries = std::move(next);
    flags.refresh(entries);
  }
};

}  // namespace

TEST_CASE("starts the build once the location's config turns sqlite_fts on", "[config-session-search-plugin]") {
  Harness harness(documents(false));
  harness.load();
  CHECK(harness.starts == 0);

  harness.setEntries(documents(true));
  CHECK(harness.starts == 1);

  // An unrelated refresh publishes no changed keys, so the build is not started again.
  harness.setEntries(documents(true));
  CHECK(harness.starts == 1);
}

TEST_CASE("starts the build immediately when sqlite_fts is already on at load", "[config-session-search-plugin]") {
  Harness harness(documents(true));
  harness.load();
  CHECK(harness.starts == 1);
}

TEST_CASE("ignores flag change batches that do not name sqlite_fts", "[config-session-search-plugin]") {
  Harness harness(documents(true));
  harness.plugin->onChanges({"artifacts", "full_codemode"});
  CHECK(harness.starts == 0);

  harness.load();
  CHECK(harness.starts == 1);

  // A batch naming sqlite_fts re-applies the currently enabled state; the
  // portable helper does not cache the latch, matching the plugin calling
  // build.start directly.
  harness.plugin->onChanges({"sqlite_fts"});
  CHECK(harness.starts == 2);
}
