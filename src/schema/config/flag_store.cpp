#include "schema/config/flag_store.hpp"

#include <stdexcept>

#include "schema/config/flag.hpp"

namespace lazycode::schema::config::flag_store {

Store::Store(std::string channel, std::optional<std::string> overrides, const std::vector<config::Entry> &entries,
             Listener onChange)
    : channel_(std::move(channel)),
      overrides_(std::move(overrides)),
      current_(resolveEntries(entries)),
      onChange_(std::move(onChange)) {}

const std::map<std::string, flag_resolve::State> &Store::current() const { return current_; }

std::map<std::string, flag_resolve::State> Store::resolveEntries(const std::vector<config::Entry> &entries) const {
  return flag_resolve::resolve(flag_resolve::Input{entries, channel_, overrides_});
}

std::vector<std::string> Store::refresh(const std::vector<config::Entry> &entries) {
  auto next = resolveEntries(entries);
  std::vector<std::string> changed;
  for (const auto &[key, description] : flag::registry()) {
    (void)description;
    const auto previous = current_.find(key);
    const auto current = next.find(key);
    const bool before = previous != current_.end() && previous->second.enabled;
    const bool after = current != next.end() && current->second.enabled;
    if (before != after) changed.push_back(key);
  }
  current_ = std::move(next);
  if (!changed.empty() && onChange_) onChange_(changed);
  return changed;
}

std::map<std::string, flag_resolve::State> Store::all(const std::vector<config::Entry> &entries) const {
  return resolveEntries(entries);
}

bool Store::enabled(std::string_view key, const std::vector<config::Entry> &entries) const {
  const auto flags = resolveEntries(entries);
  const auto found = flags.find(std::string(key));
  if (found == flags.end()) throw std::out_of_range("unknown flag: " + std::string(key));
  return found->second.enabled;
}

}  // namespace lazycode::schema::config::flag_store
