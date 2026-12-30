#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace lazycode::util::persistent_pty_binary {

inline constexpr bool nodeAvailable = true;
inline constexpr bool bunAvailable = true;
inline constexpr bool workerdAvailable = false;
inline constexpr std::string_view defaultBinary = "opencode-pty";

// OPENCODE_PTY_BIN from the process environment, when set.
std::optional<std::string> processEnvironmentOverride();

// Node runtime: an explicit OPENCODE_PTY_BIN override, otherwise the binary
// name resolved on PATH.
std::string resolveNode();
std::string resolveNode(const std::optional<std::string> &environmentOverride);

struct EmbeddedAsset {
  std::string path;
  std::string version;
  std::string sha256;

  bool operator==(const EmbeddedAsset &) const = default;
};

// The build-time pty-binding value: absent, a path string, or an embedded
// executable descriptor to install first.
using Asset = std::variant<std::monostate, std::string, EmbeddedAsset>;
using Read = std::function<std::vector<std::uint8_t>()>;

// Bun runtime: a non-empty environment override wins, then a compiled-in path
// string, otherwise an embedded asset is installed under `<bin>/opencode-pty`.
std::string resolveBun(const std::string &bin, const Asset &asset);
std::string resolveBun(const std::string &bin, const Asset &asset,
                       const std::optional<std::string> &environmentOverride, Read read = {});

// Workerd cannot run persistent PTYs. Throws with the upstream message.
std::string resolveWorkerd();

}  // namespace lazycode::util::persistent_pty_binary
