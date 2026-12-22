#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::vcs_event {

namespace events {

const event::Definition &BranchUpdated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::vcs_event
