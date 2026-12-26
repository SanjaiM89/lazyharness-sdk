#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/config.hpp"
#include "schema/permission.hpp"

namespace lazycode::schema::config_agent_plugin {

struct LegacySource {
  std::string_view pattern;
  bool primary = false;
};

// Keep in sync with the legacySources patterns and the name-strip prefixes in
// decode.
inline constexpr std::array<LegacySource, 2> legacySources{{
    LegacySource{"{agent,agents}/**/*.md", false},
    LegacySource{"{mode,modes}/*.md", true},
}};
inline constexpr std::array<std::string_view, 4> sourceDirectories{"agent", "agents", "mode", "modes"};

// Fields only V2 understands. A file that uses any of them is read as V2,
// whatever else it contains.
inline constexpr std::array<std::string_view, 4> nativeKeys{"permissions", "request", "system", "disabled"};

struct SourceFile {
  std::string directory;
  std::string filepath;
  bool primary = false;

  bool operator==(const SourceFile &) const = default;
};

// Whether `action` resolves its resource as a filesystem path. Shell resources
// are raw shell text and must not be rewritten as paths.
bool isPathAction(std::string_view action);

// Expands a leading `~`, `$HOME`, `~/`, `$HOME/` or `$HOME\` against `home`.
// POSIX home paths join with `/`; other homes join with the Windows flavor.
std::string expandHome(const std::string &resource, const std::string &home);

// Applies expandHome to path-action rules only, preserving order and other
// fields.
permission::Ruleset expandPermissions(const permission::Ruleset &rules, const std::string &home);

using Scan = std::function<std::vector<std::string>(const std::string &directory, const std::string &pattern)>;

// Scans the legacy markdown source patterns under `directory`, sorting each
// source's files before concatenating them in legacySources order. A scan
// failure yields no files, matching the plugin's fallback. When `scan` is
// empty, the filesystem glob scanner is used with ignored directories and
// absolute symlink-following results.
std::vector<SourceFile> discover(const std::string &directory, const Scan &scan = {});

// Decodes one markdown agent file. Empty content, malformed markdown,
// frontmatter that fails to decode, and both failure paths yield no document.
// Legacy files (unsupported fields and no native field) pass through V1
// decoding and migration; native files join a separate legacy variant and
// ignore unknown fields. Media tool permission names are renamed and mode
// sources force primary mode.
std::optional<config::Document> decode(const SourceFile &file, std::string_view content);

}  // namespace lazycode::schema::config_agent_plugin
