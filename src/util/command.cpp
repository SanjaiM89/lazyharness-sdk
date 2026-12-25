#include "util/command.hpp"

#include <cctype>

namespace lazycode::util::command {
namespace {

schema::command::Info info(const Definition &definition) {
  return schema::command::Info{definition.name, definition.description};
}

bool isSpace(char ch) {
  return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f' || ch == '\v';
}

bool equalsIgnoreCase(char left, char right) {
  return std::tolower(static_cast<unsigned char>(left)) == std::tolower(static_cast<unsigned char>(right));
}

// Matches `[Image\s+\d+\]` at `at`, case-insensitively for "Image".
std::optional<size_t> imagePlaceholderEnd(const std::string &input, size_t at) {
  const std::string word = "[image";
  if (input.size() - at < word.size()) return std::nullopt;
  for (size_t i = 0; i < word.size(); ++i) {
    if (!equalsIgnoreCase(input[at + i], word[i])) return std::nullopt;
  }
  size_t cursor = at + word.size();
  const size_t spaceStart = cursor;
  while (cursor < input.size() && isSpace(input[cursor])) ++cursor;
  if (cursor == spaceStart) return std::nullopt;
  const size_t digitsStart = cursor;
  while (cursor < input.size() && input[cursor] >= '0' && input[cursor] <= '9') ++cursor;
  if (cursor == digitsStart) return std::nullopt;
  if (cursor >= input.size() || input[cursor] != ']') return std::nullopt;
  return cursor + 1;
}

}  // namespace

void Editor::add(Definition definition) {
  for (auto &existing : *definitions) {
    if (existing.name == definition.name) {
      existing = std::move(definition);
      return;
    }
  }
  definitions->push_back(std::move(definition));
}

Editor Registry::editor() { return Editor{&definitions_}; }

void Registry::transform(const std::function<void(Editor &)> &edit) {
  Editor current = editor();
  edit(current);
}

std::optional<schema::command::Info> Registry::get(const std::string &name) const {
  for (const auto &definition : definitions_) {
    if (definition.name == name) return info(definition);
  }
  return std::nullopt;
}

std::vector<schema::command::Info> Registry::list() const {
  std::vector<schema::command::Info> out;
  out.reserve(definitions_.size());
  for (const auto &definition : definitions_) out.push_back(info(definition));
  return out;
}

Result<void, ExecuteError> Registry::execute(const std::string &name, const Invocation &invocation) {
  for (const auto &definition : definitions_) {
    if (definition.name != name) continue;
    const Result<void, std::string> result = definition.execute ? definition.execute(invocation) : Result<void, std::string>::ok();
    if (result.hasValue()) return Result<void, ExecuteError>::ok();
    const std::string &message = result.error();
    return Result<void, ExecuteError>::err(ExecutionError{name, message});
  }
  return Result<void, ExecuteError>::err(
      NotFoundError{name, "Command not found: " + name});
}

std::vector<std::string> parseArguments(const std::string &input) {
  std::vector<std::string> arguments;
  size_t at = 0;
  while (at < input.size()) {
    while (at < input.size() && isSpace(input[at])) ++at;
    if (at >= input.size()) break;

    if (const auto placeholderEnd = imagePlaceholderEnd(input, at)) {
      arguments.push_back(input.substr(at, *placeholderEnd - at));
      at = *placeholderEnd;
      continue;
    }

    const char ch = input[at];
    const bool atTokenStart = at == 0 || isSpace(input[at - 1]);
    if ((ch == '"' || ch == '\'') && atTokenStart) {
      const size_t close = input.find(ch, at + 1);
      if (close != std::string::npos && (close + 1 == input.size() || isSpace(input[close + 1]))) {
        arguments.push_back(input.substr(at + 1, close - at - 1));
        at = close + 1;
        continue;
      }
    }

    const size_t start = at;
    while (at < input.size() && !isSpace(input[at])) ++at;
    std::string argument = input.substr(start, at - start);
    if (argument.size() >= 2 && (argument.front() == '"' || argument.front() == '\'') &&
        argument.back() == argument.front()) {
      argument = argument.substr(1, argument.size() - 2);
    }
    arguments.push_back(std::move(argument));
  }
  return arguments;
}

}  // namespace lazycode::util::command
