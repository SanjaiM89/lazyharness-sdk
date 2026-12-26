#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/config/command.hpp"
#include "util/result.hpp"

namespace lazycode::schema::config_command_plugin {

// Keep in sync with the loadDirectory scan pattern and the name-strip prefixes
// in decode.
inline constexpr std::array<std::string_view, 2> sourceDirectories{"command", "commands"};

struct MarkdownCommand {
  std::string name;
  config::command::Info info;

  bool operator==(const MarkdownCommand &) const = default;
};

// Decodes one markdown command file. Malformed markdown and frontmatter that
// fails to decode yield no command. The body becomes the trimmed template, and
// the name is the file path relative to the config directory with the
// `command/` or `commands/` prefix and `.md` suffix removed.
std::optional<MarkdownCommand> decode(const std::string &directory, const std::string &filepath,
                                      std::string_view content);

using Scan = std::function<std::vector<std::string>(const std::string &directory, const std::string &pattern)>;
using ReadFile = std::function<std::optional<std::string>(const std::string &filepath)>;

// Scans `{command,commands}/**\/*.md`, sorts the files and decodes each one,
// skipping unreadable files and decode failures. With no callbacks, uses the
// filesystem glob scanner (absolute, dot and symlink) and safe file reader.
std::vector<MarkdownCommand> loadDirectory(const std::string &directory, const Scan &scan = {},
                                           const ReadFile &readFile = {});

// Runs a shell interpolation source and returns its combined output. Errors
// are wrapped as `Shell interpolation failed for "<source>": <message>`.
using ShellRunner = std::function<Result<std::string, std::string>(const std::string &source)>;

// Evaluates `$ARGUMENTS`/`$N` placeholders, append-on-argument-less templates,
// and `!`...`` shell interpolations. Shell callbacks run in match order; an
// empty runner with shell matches yields an error.
Result<std::string, std::string> evaluateTemplate(const std::string &template_, const std::string &input,
                                                  const ShellRunner &shell = {});

}  // namespace lazycode::schema::config_command_plugin
