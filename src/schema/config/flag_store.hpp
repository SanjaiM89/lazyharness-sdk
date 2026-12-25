#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/config.hpp"
#include "schema/config/flag_resolve.hpp"

namespace lazycode::schema::config::flag_store {

// The portable part of the Flag service: it resolves the current flag state
// from config entries plus the app channel and OPENCODE_FLAGS overrides, and
// publishes batches of keys whose enabled state flipped on refresh. Source-only
// changes (for example a flag moving from the default to config) update the
// stored snapshot without publishing.
class Store {
 public:
  using Listener = std::function<void(const std::vector<std::string> &)>;

  Store(std::string channel, std::optional<std::string> overrides, const std::vector<config::Entry> &entries,
        Listener onChange = {});

  const std::map<std::string, flag_resolve::State> &current() const;

  // Resolves `entries`, stores the new snapshot, and returns the registry keys
  // whose enabled state changed. Calls the listener with that batch only when
  // it is non-empty.
  std::vector<std::string> refresh(const std::vector<config::Entry> &entries);

  // Freshly resolved flags for `entries`, matching `Flag.all`.
  std::map<std::string, flag_resolve::State> all(const std::vector<config::Entry> &entries) const;

  // Freshly resolved enabled state for one registry key, matching
  // `Flag.enabled`.
  bool enabled(std::string_view key, const std::vector<config::Entry> &entries) const;

 private:
  std::map<std::string, flag_resolve::State> resolveEntries(const std::vector<config::Entry> &entries) const;

  std::string channel_;
  std::optional<std::string> overrides_;
  std::map<std::string, flag_resolve::State> current_;
  Listener onChange_;
};

}  // namespace lazycode::schema::config::flag_store
