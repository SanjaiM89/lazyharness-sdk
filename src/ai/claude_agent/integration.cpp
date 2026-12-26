#include "ai/claude_agent/integration.hpp"

namespace lazycode::ai::claude_agent::integration {

lazycode::schema::integration::ExternalMethod method() {
  return lazycode::schema::integration::ExternalMethod{
      .id = std::string(METHOD_ID),
      .label = std::string(methodLabel),
  };
}

std::optional<lazycode::schema::connection::Status> problem(const State &state, bool windows) {
  using Status = lazycode::schema::connection::Status;
  if (std::holds_alternative<Missing>(state)) {
    return Status{
        .status = "needs_auth",
        .message = "Claude Code is not installed. Install it, then run `claude auth login`.",
        .url = std::string(setupURL),
    };
  }
  if (const auto *failed = std::get_if<Failed>(&state)) {
    // The message already says what went wrong with Claude Code.
    return Status{.status = "needs_auth", .message = failed->message};
  }
  if (const auto *ready = std::get_if<Ready>(&state)) {
    if (!claude::probe::isLoggedIn(ready->account)) {
      return Status{.status = "needs_auth",
                    .message = claude::probe::loginMessage(ready->configDir, windows)};
    }
  }
  return std::nullopt;
}

}  // namespace lazycode::ai::claude_agent::integration
