#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "util/global.hpp"
#include "util/result.hpp"

namespace lazycode::schema::machine::identity {

struct InvalidKey {
  static constexpr std::string_view type = "Identity.InvalidKey";

  std::string file;
  std::string reason;

  std::string message() const;

  bool operator==(const InvalidKey &) const = default;
};

// An Ed25519 key that can sign: the home's, or a worker's on its side of the
// link.
struct Key {
  std::vector<uint8_t> publicKey;
  std::function<std::vector<uint8_t>(std::span<const uint8_t>)> sign;
};

// The key of a raw 32-byte Ed25519 seed. Any other length is a programmer
// error and throws.
Key fromSeed(std::span<const uint8_t> seed);

// Whether `signature` is `publicKey`'s Ed25519 signature of `bytes`: false,
// never a throw, for a malformed key or signature.
bool verify(std::span<const uint8_t> publicKey, std::span<const uint8_t> bytes, std::span<const uint8_t> signature);

// Reads the home public key and signs handshakes without exposing the raw
// seed. A successful load is cached; a failed load is tried again next call,
// so a fixed key works without a restart.
struct Interface {
  std::function<Result<std::vector<uint8_t>, InvalidKey>()> publicKey;
  std::function<Result<std::vector<uint8_t>, InvalidKey>(std::span<const uint8_t>)> sign;
  // The raw 32-byte seed, for the home's Iroh endpoint, whose endpoint id is
  // then the home's public key.
  std::function<Result<std::vector<uint8_t>, InvalidKey>()> seed;
};

// The key is stored at `global.state/machine/home-key`, created on first use
// with owner-only permissions. Every paired machine trusts this key, so it is
// never replaced.
Interface node(const util::GlobalService &global);

// Persistent identity stored through a KV-like store (base64url seed), for
// runtimes without local disk.
inline constexpr std::string_view KV_KEY = "machine.home-key";

struct Kv {
  // Missing or invalid JSON returns nothing, like get(key, { onInvalid: null }).
  std::function<std::optional<Json>(const std::string &)> get;
  std::function<void(const std::string &, const Json &)> set;
};

Interface kv(const Kv &store);

}  // namespace lazycode::schema::machine::identity

namespace lazycode::schema {

template <>
struct Codec<machine::identity::InvalidKey> {
  static machine::identity::InvalidKey decode(const Json &value);
  static Json encode(const machine::identity::InvalidKey &value);
};

}  // namespace lazycode::schema
