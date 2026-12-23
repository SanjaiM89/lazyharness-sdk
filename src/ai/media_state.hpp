#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lazycode::ai::media_state {

// Runtime-only state of a Media.Asset, kept off the serialized source: what a
// `url` source downloads with, and the payload forms read so far. Every
// protocol lowering re-reads the same payload, so they are cached. The cache
// is check-then-set and never shows in `source`.
struct AssetState {
  std::optional<std::map<std::string, std::string>> headers;
  // The middleware for `url` downloads is runtime-only and arrives with the
  // request executor; it is intentionally not part of the serializable asset.
  std::optional<std::vector<uint8_t>> bytes;
  std::optional<std::string> base64;
};

// Copies of an asset share their handle, so they share the cache like
// upstream's WeakMap entry for one object.
using Handle = std::shared_ptr<AssetState>;

Handle newState();

// The state behind a handle; every Asset has one.
AssetState &stateOf(const Handle &handle);

}  // namespace lazycode::ai::media_state
