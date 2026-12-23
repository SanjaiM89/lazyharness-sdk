#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::legacy_event_v1 {

const event::Definition &CommandExecuted();
const std::vector<event::Definition> &Definitions();

}  // namespace lazycode::schema::legacy_event_v1
