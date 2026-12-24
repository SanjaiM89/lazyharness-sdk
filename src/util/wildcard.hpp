#pragma once

#include <optional>
#include <string_view>

namespace lazycode::util::wildcard {

// Matches a path-like string against `*` and `?` wildcards. Backslashes are
// normalized to `/`. By default the platform decides case sensitivity (Windows
// ignores case); `ignoreCase` overrides it.
bool match(std::string_view input, std::string_view pattern, std::optional<bool> ignoreCase = std::nullopt);

}  // namespace lazycode::util::wildcard
