#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::location_event {

namespace events {

// The location's cached services were shut down; clients must revalidate its
// reads.
const event::Definition &Shutdown();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::location_event
