#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace lazycode::schema::session_id {

using SessionID = std::string;

// Schema.isStartingWith("ses"): the prefix, not the full generated shape.
bool isValid(std::string_view value);
std::optional<SessionID> decode(std::string_view value);

// "ses_" plus a descending time-ordered identifier.
SessionID create();

}  // namespace lazycode::schema::session_id
