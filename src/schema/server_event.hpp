#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::server_event {

namespace events {

const event::Definition &Connected();
const event::Definition &Disposed();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::server_event
