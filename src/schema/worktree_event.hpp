#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::worktree_event {

namespace events {

const event::Definition &Ready();
const event::Definition &Failed();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::worktree_event
