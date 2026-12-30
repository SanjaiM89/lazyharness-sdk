#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/session_id.hpp"

namespace lazycode::schema::cross_session {

// Message metadata key naming the session a prompt was sent from.
inline constexpr std::string_view originKey = "sessionOrigin";

struct Origin {
  session_id::SessionID sessionID;

  bool operator==(const Origin &) const = default;
};

// Decodes the optional message metadata carrying a session origin. Invalid or
// absent origin fields decode to nullopt, matching the lenient option lookup.
std::optional<Origin> decodeOrigin(const Json &metadata);

// Builds the metadata attached to prompts sent through cross-session tools.
Json metadata(const session_id::SessionID &sessionID);

// The notice prepended to a user prompt received from another session.
std::string noticeText(const session_id::SessionID &sessionID);

// Prepends the origin notice as a new user message before every user message
// whose metadata names another session.
std::vector<Json> notice(const std::vector<Json> &messages);

struct CreateInput {
  std::optional<std::string> title;
  std::optional<std::string> directory;
  std::optional<std::string> agent;
  std::optional<std::string> model;
  std::optional<std::string> prompt;
};

struct PromptInput {
  session_id::SessionID sessionID;
  std::string text;
  std::optional<bool> queue;
};

// Validates the session.create and session.prompt tool inputs. Present fields
// must satisfy the upstream non-empty string and session-id constraints.
std::optional<CreateInput> decodeCreateInput(const Json &input);
std::optional<PromptInput> decodePromptInput(const Json &input);

namespace descriptions {
inline constexpr std::string_view create =
    "Create independent sessions in existing directories only when explicitly requested by the user. Use the "
    "built-in subagent tool for ordinary delegation; subagents return results through their normal final response, "
    "not session prompting tools.";
inline constexpr std::string_view prompt =
    "Send a user-requested instruction to another independent session, immediately or queued. Use only when the "
    "user asks for cross-session communication or it is necessary within an explicitly requested cross-session "
    "workflow.";
}  // namespace descriptions

}  // namespace lazycode::schema::cross_session
