#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>

namespace lazycode::util::codemode_input_blocks {

struct Location {
  int line = 0;
  int column = 0;

  bool operator==(const Location &) const = default;
};

struct Diagnostic {
  std::string kind = "ParseError";
  std::string message;
  std::optional<Location> location;

  bool operator==(const Diagnostic &) const = default;
};

struct Collision {
  int line = 0;
  int opener = 0;

  bool operator==(const Collision &) const = default;
};

struct ParseSuccess {
  std::string code;
  std::optional<std::map<std::string, std::string>> inputs;
  std::optional<Collision> collision;

  bool operator==(const ParseSuccess &) const = default;
};

struct ParseFailure {
  Diagnostic error;

  bool operator==(const ParseFailure &) const = default;
};

using Parsed = std::variant<ParseSuccess, ParseFailure>;

// Format a diagnostic location as a stack line, matching CodeMode.formatLocation.
std::string formatLocation(const Location &location);

// Removes `// @input: <name> <<'TAG'` ... `TAG` blocks from a program and returns their text by name.
Parsed parse(const std::string &source);

// A program's parse failure, with a hint when an input block may have ended early.
Diagnostic explain(const ParseSuccess &parsed, const Diagnostic &error);

}  // namespace lazycode::util::codemode_input_blocks
