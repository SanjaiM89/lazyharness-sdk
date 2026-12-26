#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

// Type-only contracts from packages/plugin/src/{app,options,storage,worktree}.ts.
// The runtime Domain/Adapter wiring that consumes them remains unported.
namespace lazycode::schema::plugin_contracts {

// packages/plugin/src/options.ts: Readonly<Record<string, any>>.
using PluginOptions = std::map<std::string, Json>;

// packages/plugin/src/app.ts.
struct App {
  std::string name;
  std::string version;
  std::string channel;

  bool operator==(const App &) const = default;
};

// packages/plugin/src/storage.ts.
struct StorageEntry {
  std::string key;
  Json value;

  bool operator==(const StorageEntry &) const = default;
};

struct StorageScanOptions {
  std::string prefix;
  std::optional<std::string> after;
  // JavaScript number, kept as double to preserve its domain.
  std::optional<double> limit;

  bool operator==(const StorageScanOptions &) const = default;
};

struct StorageScanResult {
  std::vector<StorageEntry> entries;
  std::optional<std::string> next;

  bool operator==(const StorageScanResult &) const = default;
};

// packages/plugin/src/worktree.ts.
struct WorktreeCreateInput {
  std::string sourceDirectory;
  // Suggested destination after naming and collision handling; strategies may
  // return a different directory.
  std::string directory;
  // Starting ref, not the name of a new branch.
  std::optional<std::string> branch;

  bool operator==(const WorktreeCreateInput &) const = default;
};

struct WorktreeRemoveInput {
  std::string directory;
  bool force = false;

  bool operator==(const WorktreeRemoveInput &) const = default;
};

struct WorktreeResult {
  // Actual directory created by the strategy, used for inventory and startup.
  std::string directory;

  bool operator==(const WorktreeResult &) const = default;
};

enum class WorktreeEntryType { root, worktree };

struct WorktreeEntry {
  std::string directory;
  WorktreeEntryType type = WorktreeEntryType::root;

  bool operator==(const WorktreeEntry &) const = default;
};

}  // namespace lazycode::schema::plugin_contracts
