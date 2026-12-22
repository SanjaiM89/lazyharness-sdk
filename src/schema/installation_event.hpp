#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::installation_event {

namespace events {

const event::Definition &Updated();
const event::Definition &UpdateAvailable();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::installation_event
