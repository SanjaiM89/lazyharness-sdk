#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/formatter.hpp"

namespace lazycode::schema::formatter_builtins {

using Command = formatter::Command;
using Info = formatter::Info;

// The subset of a completed process the built-in formatter checks inspect.
struct CommandOutput {
  int exitCode = 0;
  std::string stdoutText;
};

struct ProcessRequest {
  Command command;
  std::string cwd;
};

// The effects `make` depends on upstream, as synchronous callbacks. Missing
// callbacks default to the local filesystem (findUp/readJson/readText),
// `util::which` for executables, and "not found" for npm/process lookups.
// A throw from a callback behaves like an Effect failure (the formatter is
// disabled); a failed process is represented by `std::nullopt`.
struct Input {
  std::string directory;
  std::string worktree;
  std::string bin;

  std::function<std::vector<std::string>(const std::string &)> findUp;
  std::function<Json(const std::string &)> readJson;
  std::function<std::string(const std::string &)> readText;
  std::function<std::optional<std::string>(const std::string &)> npmWhich;
  std::function<std::optional<CommandOutput>(const ProcessRequest &)> run;
  std::function<std::optional<std::string>(const std::string &)> findExecutable;
};

// Built-in formatters in upstream order: gofmt, mix, oxfmt, prettier, biome,
// zig, clang-format, ktlint, ruff, air, uv, rubocop, standardrb,
// htmlbeautifier, dart, ocamlformat, terraform, latexindent, gleam, shfmt,
// nixfmt, rustfmt, pint, ormolu, cljfmt, dfmt.
std::vector<Info> make(Input input);

}  // namespace lazycode::schema::formatter_builtins
