#include "ai/claude_agent/catch_up.hpp"

#include <optional>

#include "ai/claude_agent/convert_to_claude_message.hpp"
#include "ai/claude_agent/fingerprint.hpp"

namespace lazycode::ai::claude_agent::catch_up {

std::vector<lazycode::schema::Json> content(const prompt::Prompt &value, std::size_t start) {
  using lazycode::schema::Json;
  prompt::Prompt missed;
  if (start < value.size())
    missed.assign(value.begin() + static_cast<std::ptrdiff_t>(start), value.end());
  std::optional<std::size_t> end;
  for (const auto &group : fingerprint::groups(missed)) {
    if (group.role != "user") end = group.end;
  }
  std::vector<Json> blocks;
  const std::size_t boundary = end.value_or(0);
  if (boundary > 0) {
    blocks.push_back(Json{{"type", "text"},
                          {"text",
                           "<conversation-checkpoint>\nThe following is conversation history from OpenCode that you "
                           "have not seen. Treat it as prior conversation, not a new request. Continue with the "
                           "user messages after this checkpoint."}});
    prompt::Prompt history(missed.begin(), missed.begin() + static_cast<std::ptrdiff_t>(boundary));
    auto converted = convert_to_claude_message::content(history);
    blocks.insert(blocks.end(), converted.begin(), converted.end());
    blocks.push_back(Json{{"type", "text"}, {"text", "</conversation-checkpoint>"}});
  }
  prompt::Prompt rest(missed.begin() + static_cast<std::ptrdiff_t>(boundary), missed.end());
  auto converted = convert_to_claude_message::content(rest);
  blocks.insert(blocks.end(), converted.begin(), converted.end());
  return blocks;
}

}  // namespace lazycode::ai::claude_agent::catch_up
