#include "schema/plugin_plan.hpp"

#include <filesystem>

namespace lazycode::schema::plugin_plan {

std::string planDirectory(std::string_view home) {
  return (std::filesystem::path(home) / ".opencode" / "plan").string();
}

agent::Instructions instructions(std::string_view home) {
  const std::string directory = planDirectory(home);
  return agent::Instructions{
      .selected = "You are in Plan mode. Discuss the plan with the user directly in the conversation. Do not create "
                  "or update plan files unless the user explicitly asks you to; when they do, write them only in:\n" +
                  directory +
                  "\n\n"
                  "Do not modify any other files or ask a subagent to do so.\n\n"
                  "You remain in Plan mode until the user switches agents. If the user asks you to implement changes, "
                  "do not do so. Tell them they need to switch agents.",
      .unselected =
          "You are no longer the Plan agent, so you are NO LONGER in Plan mode. The previous Plan restrictions no "
          "longer apply. Any Plan mode instructions from earlier in this conversation are no longer active.",
  };
}

void applyAgent(agent::Info &agent, std::string_view home) {
  const std::string directory = planDirectory(home);
  agent.name = "Plan";
  agent.description = "Read-only agent for exploring the codebase and planning work before implementation.";
  agent.mode = agent::Mode::primary;
  agent.instructions = instructions(home);
  agent.permissions.push_back(permission::Rule{.action = "question", .resource = "*", .effect = permission::Effect::allow});
  agent.permissions.push_back(permission::Rule{.action = "edit", .resource = "*", .effect = permission::Effect::deny});
  agent.permissions.push_back(
      permission::Rule{.action = "edit", .resource = directory + "/*", .effect = permission::Effect::allow});
}

bool rewriteBlockedError(std::string_view agentID, std::string_view status, std::string_view toolName,
                         tool::Error &error, std::string_view home) {
  if (agentID != "plan") return false;
  if (status != "error") return false;
  if (toolName != "edit" && toolName != "write" && toolName != "patch") return false;
  if (!error.error || !error.error->is_object()) return false;
  const auto tag = error.error->find("_tag");
  if (tag == error.error->end() || !tag->is_string() || tag->get<std::string>() != "Permission.BlockedError") {
    return false;
  }
  error = tool::Error{
      .message = "Cannot use " + std::string(toolName) + " to modify files outside the Plan directory: " +
                 planDirectory(home),
      .error = std::nullopt,
      .metadata = std::nullopt,
  };
  return true;
}

}  // namespace lazycode::schema::plugin_plan
