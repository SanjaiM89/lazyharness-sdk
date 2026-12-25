#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "schema/job_recovery.hpp"
#include "schema/session_message.hpp"

namespace lazycode::ai::compaction_background {

// The most running jobs one checkpoint lists. The rest still report back when they finish.
inline constexpr std::size_t MAX = 20;
// A shell command is cut to this many characters. The list goes into the durable compaction event.
inline constexpr int64_t MAX_COMMAND_CHARS = 200;

// Explains the `<background-work>` block. The tag holds only the list, so this goes beside it.
inline constexpr std::string_view NOTE =
    "<background-work> lists this session's background jobs that were running when this checkpoint was written; "
    "each sends a <background-result> when it finishes.";

// The session's own running background jobs for compaction metadata. Subagents are listed by
// `SessionCompactionSubagents`, and work running in a subagent belongs to that subagent.
std::vector<schema::job_recovery::OutstandingItem> collect(
    const std::vector<schema::job_recovery::Recovery> &running, const std::string &sessionID);

// Renders the `<background-work>` checkpoint block, or an empty string when nothing was running.
std::string format(const schema::session_message::CompactionCompleted &message);

}  // namespace lazycode::ai::compaction_background
