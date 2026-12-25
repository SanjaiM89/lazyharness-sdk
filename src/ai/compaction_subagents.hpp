#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/session_message.hpp"

namespace lazycode::ai::compaction_subagents {

// Most recently updated idle direct children kept alongside the running ones.
inline constexpr int MAX_IDLE = 10;
// Children one checkpoint lists at most, running ones first. The list goes into the durable compaction event.
inline constexpr std::size_t MAX = 20;
inline constexpr int64_t MAX_TITLE_CHARS = 120;

// Explains the `<subagents>` block. The tag holds only the list, so this goes beside it.
inline constexpr std::string_view NOTE =
    "<subagents> lists this session's direct subagent sessions, with their status when this checkpoint was written; "
    "a subagent whose own background work is still going counts as running.";

struct Entry {
  std::string id;
  std::optional<std::string> agent;
  std::optional<std::string> title;
  std::string status;

  bool operator==(const Entry &) const = default;
};

// One entry line as it appears inside `<subagents>`.
std::string formatEntry(const Entry &entry);

// Renders the `<subagents>` checkpoint block, or an empty string when none exist.
std::string format(const schema::session_message::CompactionCompleted &message);

}  // namespace lazycode::ai::compaction_subagents
