#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/config.hpp"
#include "schema/config/compaction.hpp"
#include "schema/config/integration.hpp"
#include "schema/config/media.hpp"
#include "schema/config/tool_output.hpp"

namespace lazycode::schema::config_observers {

// One image limits configure call; fields set here match the configured entry.
using ImageConfigure = config::media::Image;

// Integration defaults apply only when no higher layer sets the key, while
// ordinary files always merge field by field. `image` returns the configure
// calls for the selected image settings in document order.
std::vector<ImageConfigure> image(const std::vector<config::integration::Entry> &entries);

struct CompactionConfigure {
  std::optional<bool> auto_;
  std::optional<bool> background;
  std::optional<config::compaction::Buffer> buffer;
  std::optional<int64_t> keep;

  bool operator==(const CompactionConfigure &) const = default;
};

// Compaction configure calls for the selected compaction settings in document
// order; a configured entry with no fields still yields an empty call.
std::vector<CompactionConfigure> compaction(const std::vector<config::integration::Entry> &entries);

// The latest configured tool output limits, or nothing when no document sets
// them. A configured empty object yields an empty Info.
std::optional<config::tool_output::Info> toolOutput(const std::vector<config::integration::Entry> &entries);

// The latest configured snapshots availability, or nothing when unset.
std::optional<bool> snapshot(const std::vector<config::integration::Entry> &entries);

// The latest configured preferred shell. As upstream, an empty shell string is
// falsy and applies nothing, so it yields nothing instead of falling back.
std::optional<std::string> shell(const std::vector<config::integration::Entry> &entries);

// `false` disables web search; a string selects that provider.
using WebSearchDefault = std::variant<bool, std::string>;

// The latest configured web search default, or nothing when unset.
std::optional<WebSearchDefault> websearch(const std::vector<config::integration::Entry> &entries);

// Configured watcher ignore lists in document order. An empty list still
// produces one empty add call, matching upstream's truthy array check.
std::vector<std::vector<std::string>> locationWatcher(
    const std::vector<config::integration::Entry> &entries);

// Resolved worktree parent directories in document order: `~/` expands under
// home, other relative paths resolve against the project's canonical checkout.
std::vector<std::string> worktree(const std::vector<config::integration::Entry> &entries,
                                  const std::string &home, const std::string &projectCanonical);

}  // namespace lazycode::schema::config_observers
