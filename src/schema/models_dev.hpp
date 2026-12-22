#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::models_dev {

namespace events {

const event::Definition &Refreshed();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::models_dev
