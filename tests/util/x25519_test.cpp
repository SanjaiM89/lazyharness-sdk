#include <catch2/catch_test_macros.hpp>

#include <openssl/evp.h>

#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "util/x25519.hpp"

using lazycode::util::x25519::BASE;
using lazycode::util::x25519::derivePublicKey;
using lazycode::util::x25519::Key;
using lazycode::util::x25519::scalarMult;
using lazycode::util::x25519::sharedSecret;

namespace {

Key hex(const std::string &value) {
  REQUIRE(value.size() == 64);
  Key out{};
  for (size_t i = 0; i < 32; ++i) {
    out[i] = static_cast<uint8_t>(std::stoi(value.substr(i * 2, 2), nullptr, 16));
  }
  return out;
}

using Bytes = std::vector<uint8_t>;

Bytes randomBytes() {
  static std::mt19937_64 rng(std::random_device{}());
  Bytes out(32);
  for (auto &byte : out) byte = static_cast<uint8_t>(rng() & 0xff);
  return out;
}

Key toKey(const Bytes &bytes) {
  Key out{};
  for (size_t i = 0; i < 32; ++i) out[i] = bytes[i];
  return out;
}

Key runtimePublicKey(const Bytes &privateKey) {
  EVP_PKEY *key = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, privateKey.data(), privateKey.size());
  REQUIRE(key != nullptr);
  size_t length = 32;
  Bytes out(32);
  REQUIRE(EVP_PKEY_get_raw_public_key(key, out.data(), &length) == 1);
  EVP_PKEY_free(key);
  return toKey(out);
}

Bytes runtimeShared(const Bytes &privateKey, const Bytes &peerPublicKey) {
  EVP_PKEY *privatePkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, privateKey.data(), 32);
  EVP_PKEY *publicPkey = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, peerPublicKey.data(), 32);
  REQUIRE(privatePkey != nullptr);
  REQUIRE(publicPkey != nullptr);
  EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new(privatePkey, nullptr);
  REQUIRE(ctx != nullptr);
  REQUIRE(EVP_PKEY_derive_init(ctx) == 1);
  REQUIRE(EVP_PKEY_derive_set_peer(ctx, publicPkey) == 1);
  size_t length = 32;
  Bytes out(32);
  REQUIRE(EVP_PKEY_derive(ctx, out.data(), &length) == 1);
  EVP_PKEY_CTX_free(ctx);
  EVP_PKEY_free(publicPkey);
  EVP_PKEY_free(privatePkey);
  return out;
}

}  // namespace

TEST_CASE("reproduces RFC 7748 section 5.2's vectors", "[x25519]") {
  REQUIRE(scalarMult(hex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4"),
                     hex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c")) ==
          hex("c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552"));
  REQUIRE(scalarMult(hex("4b66e9d4d1b4673c5ad22691957d6af5c11b6421e0ea01d42ca4169e7918ba0d"),
                     hex("e5210f12786811d3f4b7959d0538ae2c31dbe7106fc03c3efc4cd549c715a493")) ==
          hex("95cbde9476e8907d7aade45cb4b873f88b595a68799fa152e6f8f7647aac7957"));
}

TEST_CASE("reproduces RFC 7748 section 5.2's iterated vector after 1 iteration", "[x25519]") {
  const auto iterate = [](int count) {
    Key k = BASE;
    Key u = BASE;
    for (int i = 0; i < count; ++i) {
      const Key next = scalarMult(k, u);
      u = k;
      k = next;
    }
    return k;
  };
  REQUIRE(iterate(1) == hex("422c8e7a6227d7bca1350b3e2bb7279f7897b87bb6854b783c60e80311ae3079"));
}

TEST_CASE("reproduces RFC 7748 section 6.1's Diffie-Hellman", "[x25519]") {
  const Key alice = hex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
  const Key bob = hex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb");
  const Key alicePublic = scalarMult(alice, BASE);
  const Key bobPublic = scalarMult(bob, BASE);
  REQUIRE(alicePublic == hex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a"));
  REQUIRE(bobPublic == hex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f"));
  const Key shared = hex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
  REQUIRE(scalarMult(alice, bobPublic) == shared);
  REQUIRE(scalarMult(bob, alicePublic) == shared);
}

TEST_CASE("agrees with this runtime's X25519 on 64 random key pairs and peer keys", "[x25519]") {
  for (int i = 0; i < 64; ++i) {
    const Bytes local = randomBytes();
    const Bytes remote = randomBytes();
    const Key localKey = toKey(local);
    REQUIRE(scalarMult(localKey, BASE) == runtimePublicKey(local));
    const Key remotePublic = runtimePublicKey(remote);
    REQUIRE(scalarMult(localKey, remotePublic) == toKey(runtimeShared(local, Bytes(remotePublic.begin(), remotePublic.end()))));
    const Bytes u = randomBytes();
    REQUIRE(scalarMult(localKey, toKey(u)) == toKey(runtimeShared(local, u)));
  }
}

TEST_CASE("gives all zeros for a low-order point", "[x25519]") {
  const std::vector<Key> points = {
      Key{},
      hex("0100000000000000000000000000000000000000000000000000000000000000"),
      hex("e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800"),
      hex("5f9c95bca3508c24b1d0b1559c83ef5b04445cc4581c8e86d8224eddd09f1157"),
      hex("ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f"),
      hex("edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f"),
      hex("eeffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f"),
  };
  for (const auto &point : points) {
    REQUIRE(scalarMult(toKey(randomBytes()), point) == Key{});
  }
}

TEST_CASE("never writes to its inputs", "[x25519]") {
  const Key k = toKey(randomBytes());
  const Key u = runtimePublicKey(randomBytes());
  const Key kCopy = k;
  const Key uCopy = u;
  scalarMult(k, u);
  REQUIRE(k == kCopy);
  REQUIRE(u == uCopy);
}

TEST_CASE("throws RangeError on non-32-byte keys", "[x25519]") {
  const Key valid = toKey(randomBytes());
  for (const size_t length : {size_t{0}, size_t{1}, size_t{16}, size_t{31}, size_t{33}}) {
    const std::vector<uint8_t> bad(length);
    REQUIRE_THROWS_AS(derivePublicKey(bad), std::range_error);
    REQUIRE_THROWS_AS(scalarMult(bad, valid), std::range_error);
    REQUIRE_THROWS_AS(scalarMult(valid, bad), std::range_error);
    REQUIRE_FALSE(sharedSecret(bad, valid).has_value());
  }
}
