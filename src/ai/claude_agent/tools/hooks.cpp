#include "ai/claude_agent/tools/hooks.hpp"

#include <string>

namespace lazycode::ai::claude_agent::tools::hooks {
namespace {

std::string stringField(const schema::Json &input, const char *key) {
  if (!input.is_object()) return {};
  const auto found = input.find(key);
  if (found == input.end() || !found->is_string()) return {};
  return found->get<std::string>();
}

}  // namespace

Options make(pending::Pending pending) {
  Callback before = [pending](const schema::Json &input) mutable {
    if (stringField(input, "hook_event_name") == "PreToolUse") {
      pending.before(stringField(input, "tool_use_id"), stringField(input, "tool_name"));
    }
    return schema::Json::object();
  };

  Callback after = [pending](const schema::Json &input) mutable {
    if (stringField(input, "hook_event_name") != "PostToolUse") return schema::Json::object();
    const auto replacement = pending.after(stringField(input, "tool_use_id"));
    if (!replacement) return schema::Json::object();
    return schema::Json{{"hookSpecificOutput",
                         schema::Json{{"hookEventName", "PostToolUse"}, {"updatedMCPToolOutput", *replacement}}}};
  };

  Options options;
  options.PreToolUse.push_back(Group{{before}});
  options.PostToolUse.push_back(Group{{after}});
  return options;
}

}  // namespace lazycode::ai::claude_agent::tools::hooks
