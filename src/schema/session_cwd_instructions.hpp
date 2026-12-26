#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/instructions.hpp"
#include "schema/session_cwd.hpp"

namespace lazycode::schema::session_cwd_instructions {

inline constexpr std::string_view KEY = "core/cwd-instructions";
inline constexpr std::string_view REMOVED_TEXT =
    "The previous working directory instructions no longer apply.";

// InstructionDiscovery.File: an absolute path or remote URL and its content.
struct File {
  std::string path;
  std::string content;

  bool operator==(const File &) const = default;
};

// The stored source value: one instruction file or several ancestor files.
using Value = std::variant<File, std::vector<File>>;

// Location facts the decisions depend on. local is the Location's own
// environment flag; environmentID and directory identify that environment and
// its working directory.
struct Context {
  bool local = true;
  std::string environmentID;
  std::string directory;
  std::string projectDirectory;
};

// InstructionDiscovery.filenames: CLAUDE.md stands in for AGENTS.md in a
// directory that has none.
std::vector<std::string> filenames(bool claude);

// InstructionDiscovery.render over the file list, joined by a blank line.
std::string render(const std::vector<File> &files);
std::string render(const Value &value);

// The cwd used when the session has none stored: only a non-local Location
// falls back to its own directory, because the server's local process may
// still be looking at a local directory itself.
std::optional<session_cwd::Resolved> effectiveCwd(const std::optional<session_cwd::Resolved> &cwd, bool local,
                                                 const std::string &directory,
                                                 const std::string &environmentID);

// Local InstructionDiscovery already covers the current directory and any
// ancestor between the project root and it.
bool coveredByDiscovery(const Context &context, const session_cwd::Resolved &cwd);

// Project discovery off, unavailable cwd/environment or discovery coverage all
// skip reading without waking a sandbox.
bool shouldSkip(const std::optional<session_cwd::Resolved> &effective, bool discoveryProject,
                const Context &context, bool environmentAvailable);

// On another location, walk no higher than the project root; otherwise stop at
// the cwd itself.
std::string stopDirectory(const Context &context, const session_cwd::Resolved &cwd);

// Folds discoverUp's partial result: preserve previously loaded instructions
// on a transient error via unavailable, otherwise keep readable ancestor
// files or report removed.
::lazycode::util::instructions::ReadValue<Value> readResult(bool unavailable, bool hasStored,
                                                            const std::vector<File> &files);

// Before probing a non-Ready environment: unavailable when instructions were
// previously stored, removed otherwise.
::lazycode::util::instructions::ReadValue<Value> nonReadyResult(bool hasStored);

// Closes the read into the `core/cwd-instructions` instruction source.
::lazycode::util::instructions::List makeSource(std::function<::lazycode::util::instructions::ReadValue<Value>()> read);

}  // namespace lazycode::schema::session_cwd_instructions

namespace lazycode::schema {

template <>
struct Codec<session_cwd_instructions::File> {
  static session_cwd_instructions::File decode(const Json &value);
  static Json encode(const session_cwd_instructions::File &value);
};

}  // namespace lazycode::schema
