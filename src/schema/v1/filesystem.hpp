#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::filesystem_v1 {

namespace events {

const event::Definition &Edited();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::filesystem_v1
