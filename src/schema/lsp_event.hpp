#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::lsp_event {

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::lsp_event
