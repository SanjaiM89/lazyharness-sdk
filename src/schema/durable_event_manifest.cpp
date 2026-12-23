#include "schema/durable_event_manifest.hpp"

#include "schema/session_event.hpp"
#include "schema/worktree.hpp"

namespace lazycode::schema::durable_event_manifest {

const std::map<std::string, event::Definition> &Durable() {
  static const std::map<std::string, event::Definition> definitions = [] {
    std::vector<event::Definition> all = session_event::DurableDefinitions();
    all.push_back(worktree::events::Resolved());
    return event::durableMap(std::move(all));
  }();
  return definitions;
}

}  // namespace lazycode::schema::durable_event_manifest
