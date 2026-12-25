#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"
#include "schema/environment.hpp"
#include "schema/session_metadata.hpp"

namespace lazycode::schema::session_cwd {

using Metadata = session_metadata::SessionMetadata;

// Internal session_v2.metadata key holding the experimental session cwd.
inline constexpr std::string_view METADATA_KEY = "$opencode_experimental_cwd";

struct Stored {
  std::optional<environment::Place> cwd;
  std::optional<Metadata> metadata;

  bool operator==(const Stored &) const = default;
};

// Extracts and strips the experimental cwd from session metadata. Invalid
// stored places are ignored, and an empty remaining metadata object is absent.
Stored readStored(const std::optional<Metadata> &metadata);

// Replaces or removes the experimental cwd while preserving every other
// metadata entry. Returns nullopt for absent/empty metadata.
std::optional<Metadata> writeStored(const std::optional<Metadata> &metadata,
                                    const std::optional<environment::Place> &cwd);

// A session cwd bound to its environment: where it is on disk and which
// environment resolves it.
struct Resolved {
  std::string absolute;
  environment::Place::Environment environment;

  bool operator==(const Resolved &) const = default;
};

// The path as the model writes it: plain on the Location's own environment,
// `machine:/path` on another environment.
std::string format(const Resolved &cwd, const std::string &path, const std::string &locationEnvironmentID);

struct Described {
  std::string path;
  std::optional<std::string> machine;

  bool operator==(const Described &) const = default;
};

// The cwd as the model writes it, naming the machine for a paired machine.
Described describe(const Resolved &cwd, const std::string &locationEnvironmentID);

}  // namespace lazycode::schema::session_cwd
