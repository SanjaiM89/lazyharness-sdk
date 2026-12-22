#pragma once

#include <vector>

#include "schema/event.hpp"

namespace lazycode::schema::mcp_event {

namespace events {

const event::Definition &ToolsChanged();
const event::Definition &ResourcesChanged();
const event::Definition &StatusChanged();
// Experimental: MCP Events is a draft extension; may change without
// compatibility guarantees.
const event::Definition &ExperimentalEvent();
const event::Definition &ExperimentalSubscriptionChanged();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::mcp_event
