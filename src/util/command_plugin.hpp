#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/prompt_input.hpp"
#include "schema/session_inbox.hpp"
#include "util/command.hpp"
#include "util/result.hpp"

namespace lazycode::util::command_plugin {

struct PromptArgument {
  std::string name;
  bool required = false;

  bool operator==(const PromptArgument &) const = default;
};

// The text-bearing MCP prompt content variants: plain text, embedded text
// resources, and binary resources (which contribute no text).
struct Content {
  enum class Kind { text, resourceText, resourceBinary };
  Kind kind = Kind::text;
  std::string text;

  bool operator==(const Content &) const = default;
};

struct McpPrompt {
  std::string server;
  std::string name;
  std::optional<std::string> description;
  std::vector<PromptArgument> arguments;

  bool operator==(const McpPrompt &) const = default;
};

struct McpPromptRequest {
  std::string server;
  std::string name;
  std::map<std::string, std::string> args;

  bool operator==(const McpPromptRequest &) const = default;
};

struct Message {
  std::string role;
  Content content;

  bool operator==(const Message &) const = default;
};

struct PromptResult {
  std::vector<Message> messages;

  bool operator==(const PromptResult &) const = default;
};

struct McpCallbacks {
  std::function<std::vector<McpPrompt>()> prompts;
  std::function<Result<std::optional<PromptResult>, std::string>(const McpPromptRequest &)> prompt;
};

struct SessionPrompt {
  std::string sessionID;
  schema::prompt_input::Prompt prompt;
  schema::session_inbox::Delivery delivery = schema::session_inbox::Delivery::steer;
};

struct InstallOptions {
  // The project directory substituted for ${path} in built-in templates.
  std::string directory;
  McpCallbacks mcp;
  std::function<Result<void, std::string>(const SessionPrompt &)> sessionPrompt;
};

// Appends trimmed user text to a template: templates containing $ARGUMENTS
// substitute it literally, otherwise the text follows a blank line when non-empty.
std::string append(const std::string &templateText, const std::string &input);

// Substitutes ${path} with the directory, then appends the user input.
std::string render(const std::string &templateText, const std::string &directory, const std::string &input);

// Extracts the text sent as the prompt result for one MCP content block.
std::string promptMessageText(const Content &content);

// `<sanitized server>:<sanitized prompt>` command name.
std::string mcpCommandName(const std::string &server, const std::string &prompt);
std::string sanitize(const std::string &value);

// The error message for required MCP prompt arguments the user omitted.
std::string missingArgumentsError(const std::string &name,
                                  const std::vector<PromptArgument> &declared,
                                  const std::vector<std::string> &args);

// Maps declared argument names to the parsed values that were supplied.
std::map<std::string, std::string> promptArguments(const std::vector<PromptArgument> &declared,
                                                   const std::vector<std::string> &args);

// Joins each message's text with newlines and trims the result.
std::string joinPromptMessages(const PromptResult &result);

// Registers the built-in init/review commands and the current MCP prompts on
// the registry.
void install(command::Registry &registry, const InstallOptions &options);

}  // namespace lazycode::util::command_plugin
