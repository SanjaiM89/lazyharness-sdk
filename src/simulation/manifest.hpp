#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <variant>

#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::simulation::manifest {

using Json = schema::Json;

struct Viewport {
  int64_t cols = 0;
  int64_t rows = 0;

  bool operator==(const Viewport &) const = default;
};

struct TimelineRecording {
  std::string timeline;

  bool operator==(const TimelineRecording &) const = default;
};

struct VideoRecording {
  std::string video;
  std::optional<int64_t> fps;

  bool operator==(const VideoRecording &) const = default;
};

using Recording = std::variant<TimelineRecording, VideoRecording>;

struct Manifest {
  struct Endpoints {
    std::string ui;
    std::string backend;

    bool operator==(const Endpoints &) const = default;
  } endpoints;
  std::optional<Viewport> viewport;
  std::optional<Recording> recording;

  bool operator==(const Manifest &) const = default;
};

struct ResolveError {
  // "config" | "not-found" | "read" | "decode"
  std::string reason;
  std::optional<std::string> path;
  std::string message;
  std::optional<Json> cause;

  bool operator==(const ResolveError &) const = default;
};

inline const Manifest defaults{{"ws://127.0.0.1:40900", "ws://127.0.0.1:40950"}, std::nullopt, std::nullopt};

struct ReadFailure {
  bool notFound = false;
  std::string message;
};

using ReadResult = Result<std::string, ReadFailure>;

struct ResolveInput {
  // Mirrors Config.schema/Config.String inputs; nullopt means the variable is
  // unset (and defaults apply where configured).
  std::optional<std::string> opencodeDrive;
  std::optional<std::string> xdgStateHome;
  std::optional<std::string> driveRegistryDir;
  std::string home;
  std::function<ReadResult(const std::string &)> readFileString;
};

// Decodes and validates a manifest document.
Result<Manifest, std::string> decode(const Json &value);

// Resolves a manifest from environment config and the instance registry file.
Result<Manifest, ResolveError> resolve(const ResolveInput &input);

// Resolves from the real process environment and filesystem.
Result<Manifest, ResolveError> resolve();

}  // namespace lazycode::simulation::manifest
