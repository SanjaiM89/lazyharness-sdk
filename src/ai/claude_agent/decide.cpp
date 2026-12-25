#include "ai/claude_agent/decide.hpp"

#include <set>

#include "ai/claude_agent/fingerprint.hpp"

namespace lazycode::ai::claude_agent::sync_decision {

Decision decide(const prompt::Prompt &value, const sync_record::Record *record) {
  const std::vector<sync_record::Checkpoint> saved = record ? record->history : std::vector<sync_record::Checkpoint>{};
  std::vector<fingerprint::CheckpointHash> prefix;
  if (record && record->interrupted) {
    for (const auto &checkpoint : saved) prefix.push_back(fingerprint::CheckpointHash{checkpoint.hash});
  }
  const auto groups = fingerprint::groups(value, prefix);
  if (saved.empty()) return Decision{"fresh", 0};

  std::size_t matched = 0;
  while (matched < saved.size() && matched < groups.size()) {
    if (saved[matched].hash != groups[matched].hash) break;
    matched++;
  }
  if (matched == 0) return Decision{"fresh", 0};
  // Changed histories need an isolated branch, or a rebuild when no safe
  // checkpoint survives.
  if (matched < saved.size()) return Decision{"changed", 0};

  // Claude's drained transcript owns the interrupted reply, not OpenCode's
  // partial copy.
  const bool interrupted = record && record->interrupted;
  while (interrupted && matched < groups.size() && groups[matched].role == "assistant") {
    const auto &reply = value[groups[matched].start];
    if (reply.role != prompt::Role::Assistant) break;
    bool hasToolCall = false;
    for (const auto &part : reply.content) {
      if (part.type == prompt::Part::Type::ToolCall) {
        hasToolCall = true;
        break;
      }
    }
    if (hasToolCall) break;
    matched++;
  }
  const std::size_t start = matched < groups.size() ? groups[matched].start : value.size();
  if (interrupted && start == value.size()) return Decision{"changed", 0};
  bool missedNonUser = false;
  for (std::size_t index = matched; index < groups.size(); index++) {
    if (groups[index].role != "user") {
      missedNonUser = true;
      break;
    }
  }
  return Decision{missedNonUser ? "catch-up" : "continue", start};
}

std::optional<Boundary> boundary(const prompt::Prompt &value, const sync_record::Record *record) {
  const auto groups = fingerprint::groups(value);
  const std::vector<sync_record::Checkpoint> history =
      record ? record->history : std::vector<sync_record::Checkpoint>{};
  std::set<std::string> pending;
  std::optional<Boundary> found;
  for (std::size_t i = 0; i < groups.size(); i++) {
    const auto &group = groups[i];
    // Undo can resubmit identical input; keep the current user group for the
    // new turn.
    if (i == groups.size() - 1 && group.role == "user") break;
    if (i >= history.size() || history[i].hash != group.hash) break;
    for (std::size_t m = group.start; m < group.end; m++) {
      const auto &message = value[m];
      if (message.role == prompt::Role::System) continue;
      for (const auto &part : message.content) {
        if (part.type == prompt::Part::Type::ToolCall) pending.insert(part.toolCallId);
        if (part.type == prompt::Part::Type::ToolResult) pending.erase(part.toolCallId);
      }
    }
    if (history[i].claudeMessageID && pending.empty()) {
      Boundary next;
      next.messageID = *history[i].claudeMessageID;
      next.start = group.end;
      next.history.assign(history.begin(), history.begin() + static_cast<std::ptrdiff_t>(i + 1));
      found = std::move(next);
    }
  }
  return found;
}

}  // namespace lazycode::ai::claude_agent::sync_decision
