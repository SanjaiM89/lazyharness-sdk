#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace lazycode::util::x25519 {

using Key = std::array<uint8_t, 32>;

// The u-coordinate of the Curve25519 base point, 9.
inline constexpr Key BASE = {9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                             0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

// RFC 7748 X25519(k, u). Throws std::range_error unless both keys are 32 bytes.
Key scalarMult(std::span<const uint8_t> k, std::span<const uint8_t> u);

Key derivePublicKey(std::span<const uint8_t> privateKey);

// The shared secret, or nothing unless both keys are 32 bytes.
std::optional<Key> sharedSecret(std::span<const uint8_t> privateKey, std::span<const uint8_t> peerPublicKey);

}  // namespace lazycode::util::x25519
