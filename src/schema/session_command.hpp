#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "schema/prompt_input.hpp"
#include "schema/session_inbox.hpp"
#include "util/command.hpp"
#include "util/result.hpp"

namespace lazycode::schema::session_command {

// The fields SessionCommand.execute reads from the session, command text and
// optional prompt attachments.
struct ExecuteInput {
  std::string sessionID;
  std::string command;
  std::string text;
  std::optional<std::vector<prompt_input::FileAttachment>> files;
  std::optional<std::vector<prompt::AgentAttachment>> agents;
  std::optional<std::vector<prompt_input::SkillAttachment>> skills;
  std::optional<session_inbox::Delivery> delivery;
};

// Awaits plugin activation, then executes the named registered command with
// the session prompt and delivery (default `"steer"`). Command lookup and
// callback failures propagate unchanged.
Result<void, util::command::ExecuteError> execute(const ExecuteInput &input,
                                                  const std::function<void()> &awaitActivation,
                                                  util::command::Registry &commands);

}  // namespace lazycode::schema::session_command
