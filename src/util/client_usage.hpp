#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/session_message.hpp"

namespace lazycode::util::client_usage {

// The assistant step whose tokens fill the context window now: the latest one
// after the last completed compaction and before the revert boundary. Returns
// nullptr when no such step has reported usage.
const schema::session_message::Assistant *lastAssistantWithUsage(
    const std::vector<schema::session_message::Info> &messages,
    const std::optional<std::string> &boundary = std::nullopt);

}  // namespace lazycode::util::client_usage
