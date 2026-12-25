#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lazycode::util::oauth_dpop {

// A private P-256 device key as a JWK, stored with the credential it signs for.
struct Key {
  std::string kty = "EC";
  std::string crv = "P-256";
  std::string x;
  std::string y;
  std::string d;

  bool operator==(const Key &) const = default;
};

struct ProofInput {
  Key key;
  std::string url;
  std::string jti;
  std::int64_t iat = 0;
  std::optional<std::string> nonce;
};

// Makes a new device key.
Key key();

// Signs a DPoP proof for a POST to `url`. `jti` must be unique per request and
// `iat` is in Unix seconds. Throws std::invalid_argument for an invalid key or
// URL.
std::string proof(const ProofInput &input);

}  // namespace lazycode::util::oauth_dpop
