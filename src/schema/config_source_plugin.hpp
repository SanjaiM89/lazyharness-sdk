#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/config.hpp"
#include "util/fs_util.hpp"

namespace lazycode::schema::config_source_plugin {

enum class OperationType { add, remove };

struct Operation {
  OperationType type = OperationType::add;
  std::string target;
  std::map<std::string, Json> options;
  std::optional<int64_t> mtime;

  bool operator==(const Operation &) const = default;
};

// Parses a configured plugin value: an entry object adds with its package and
// options, a plain string adds, a leading `-` removes, and a lone `-` throws.
Operation parse(const config::plugin::Plugin &input);

// Resolves an add operation's target against a document directory: file URLs
// become filesystem paths, `./` and `../` resolve from `directory`, and every
// other target is preserved. Remove operations are returned unchanged.
Operation resolveTarget(const Operation &operation, const std::string &directory);

using IsFile = std::function<bool(const std::string &)>;

// Parses and resolves plugin values from document entries in order. Absolute
// local files are dropped (configured plugin paths must be directories);
// optional document path supplies the base directory and `locationDirectory`
// is the fallback. When `isFile` is omitted the filesystem is checked.
std::vector<Operation> configuredOperations(const std::vector<config::Entry> &entries,
                                            const std::string &locationDirectory, const IsFile &isFile = {});

struct SourceItem {
  std::string root;
  Operation operation;

  bool operator==(const SourceItem &) const = default;
};

// Discovers plugins from config directory entries' `plugin` and `plugins`
// folders, tagging each add operation with its config directory root.
std::vector<SourceItem> discover(const std::vector<config::Entry> &entries, const util::fs_util::Service &fs);

struct ShadowContext {
  bool git = false;
  std::string projectDirectory;
  std::string projectCanonical;
};

using Resolve = std::function<std::string(const std::string &)>;

// Drops canonical-checkout copies of `.opencode` plugin sources when a nested
// git worktree inside that checkout provides the same relative plugin path.
// When `resolve` is omitted the filesystem's canonical resolver is used.
std::vector<Operation> shadowNestedWorktree(const ShadowContext &context, const std::vector<SourceItem> &items,
                                           const Resolve &resolve = {});

}  // namespace lazycode::schema::config_source_plugin
