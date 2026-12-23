#pragma once

#include <optional>
#include <string_view>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// Query booleans arrive as the strings "true" and "false"; anything else is
// not a value the route accepts.
std::optional<bool> booleanFromString(std::string_view value);

// server.project: project routes.
Group makeProjectGroup();

}  // namespace lazycode::protocol::groups
