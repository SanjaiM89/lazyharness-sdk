#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/config.hpp"

namespace lazycode::schema::config::flag_resolve {

enum class Source { env, config, default_ };
std::string_view toString(Source source);

struct State {
  bool enabled = false;
  /// Where `enabled` came from, highest priority first.
  Source source = Source::default_;

  bool operator==(const State &) const = default;
};

// `OPENCODE_FLAGS`, a comma-separated list such as `artifacts,-media_blob`; a leading `-` turns a flag off, and
// `all` enables all flags except opt-in-only flags and any disabled in the same list, as in `all,-media_blob`.
struct Input {
  std::vector<config::Entry> entries;
  std::string channel;
  std::optional<std::string> overrides;
};

// Resolves every flag: `OPENCODE_FLAGS` (`key` or `-key`, then `all`), then `experimental.<key>` from the
// highest-priority document that sets `experimental` (the same document every other `experimental` setting
// reads), then `all_flags: true` from the highest-priority document that sets `all_flags`, so a global switch
// survives a project's own `experimental` block, then on for local and dev builds. `all_flags: false` falls
// through rather than turning flags off. Opt-in-only flags skip both wildcards and default to off on every
// channel. Local-only flags are off outside local and dev builds, whatever the environment or config say.
// A remote kill switch belongs above `OPENCODE_FLAGS` here.
std::map<std::string, State> resolve(const Input &input);

}  // namespace lazycode::schema::config::flag_resolve
