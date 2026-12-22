#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::schema::config::flag {

// The OPENCODE_FLAGS entry that enables all flags except opt-in-only flags,
// as in `all,-media_blob`.
inline constexpr std::string_view wildcard = "all";

// Flags default to on in local and dev builds and off in releases, except for
// opt-in-only flags, which must be named explicitly in `experimental.<key>` or
// `OPENCODE_FLAGS`.
const std::map<std::string, std::string, std::less<>> &registry();
std::optional<std::string> description(std::string_view key);

// Flags the server reports to clients, so they can adapt their UI.
const std::vector<std::string> &ui();

bool optInOnly(std::string_view key);
// Flags that stay off outside local and dev builds, whatever OPENCODE_FLAGS
// or config say.
bool localOnly(std::string_view key);

}  // namespace lazycode::schema::config::flag
