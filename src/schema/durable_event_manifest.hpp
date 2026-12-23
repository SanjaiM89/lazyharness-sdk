#pragma once

#include <map>
#include <string>

#include "schema/event.hpp"

namespace lazycode::schema::durable_event_manifest {

// Durable definitions indexed by `type.version`: every durable session event
// plus the worktree resolution.
const std::map<std::string, event::Definition> &Durable();

}  // namespace lazycode::schema::durable_event_manifest
