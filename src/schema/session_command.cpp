#include "schema/session_command.hpp"

#include <utility>

namespace lazycode::schema::session_command {

Result<void, util::command::ExecuteError> execute(const ExecuteInput &input,
                                                  const std::function<void()> &awaitActivation,
                                                  util::command::Registry &commands) {
  if (awaitActivation) awaitActivation();
  prompt_input::Prompt prompt;
  prompt.text = input.text;
  prompt.files = input.files;
  prompt.agents = input.agents;
  prompt.skills = input.skills;
  util::command::Invocation invocation;
  invocation.sessionID = input.sessionID;
  invocation.prompt = std::move(prompt);
  invocation.delivery = input.delivery.value_or(session_inbox::Delivery::steer);
  return commands.execute(input.command, invocation);
}

}  // namespace lazycode::schema::session_command
