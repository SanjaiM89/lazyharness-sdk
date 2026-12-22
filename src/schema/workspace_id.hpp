#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "util/result.hpp"

namespace lazycode::schema::workspace_id {

using WorkspaceID = std::string;

// ^wrk_[A-Za-z0-9_-]+$
bool isValid(std::string_view value);

// Decodes a workspace ID, reporting an error for a malformed one.
std::optional<WorkspaceID> decode(std::string_view value);

std::string create();
// Returns id when given, otherwise a fresh ID.
std::string ascending(std::optional<std::string> id = std::nullopt);

}  // namespace lazycode::schema::workspace_id

namespace lazycode::schema::project_id {

using ProjectID = std::string;

// The ID of the global project.
inline constexpr std::string_view Global = "global";

}  // namespace lazycode::schema::project_id
