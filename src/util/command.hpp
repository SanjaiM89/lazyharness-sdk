#pragma once

#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/command.hpp"
#include "schema/prompt_input.hpp"
#include "schema/session_inbox.hpp"
#include "util/result.hpp"

namespace lazycode::util::command {

struct Invocation {
  std::string sessionID;
  schema::prompt_input::Prompt prompt;
  schema::session_inbox::Delivery delivery = schema::session_inbox::Delivery::steer;
};

struct Definition {
  std::string name;
  std::optional<std::string> description;
  std::function<Result<void, std::string>(const Invocation &)> execute;
};

struct NotFoundError {
  std::string command;
  std::string message;
};

struct ExecutionError {
  std::string command;
  std::string message;
};

using ExecuteError = std::variant<NotFoundError, ExecutionError>;

struct Editor {
  std::vector<Definition> *definitions = nullptr;

  // Replaces any existing definition with the same name, keeping its list position.
  void add(Definition definition);
};

class Registry {
 public:
  // Applies batched editor changes; the editor adds directly to the registry.
  void transform(const std::function<void(Editor &)> &edit);

  std::optional<schema::command::Info> get(const std::string &name) const;
  std::vector<schema::command::Info> list() const;

  Result<void, ExecuteError> execute(const std::string &name, const Invocation &invocation);

 private:
  Editor editor();
  std::vector<Definition> definitions_;
};

// Splits a command's argument text on whitespace, keeping quoted strings and
// `[Image N]` placeholders whole. A quote only groups words when it opens and
// closes a whole argument, so apostrophes inside words stay literal.
std::vector<std::string> parseArguments(const std::string &input);

}  // namespace lazycode::util::command
