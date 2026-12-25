#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace lazycode::util::push_crypto {

// Domain separation context shared with the mobile client.
inline constexpr std::string_view CONTEXT = "OpenCode mobile notifications v2";

struct Agreement {
  std::string serverKey;
  std::string secret;

  bool operator==(const Agreement &) const = default;
};

// A generated or imported P-256 key pair used by the relay side.
class ServerKey {
 public:
  ServerKey();
  ~ServerKey();
  ServerKey(ServerKey &&) noexcept;
  ServerKey &operator=(ServerKey &&) noexcept;
  ServerKey(const ServerKey &) = delete;
  ServerKey &operator=(const ServerKey &) = delete;

  // Uncompressed P-256 public point as standard base64.
  std::string publicKeyBase64() const;

  struct Impl;

 private:
  explicit ServerKey(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;

  friend std::optional<Agreement> agree(const ServerKey &server, std::string_view phoneKeyBase64,
                                        std::string_view id);
  friend ServerKey serverKeyFromPrivate(std::span<const uint8_t> privateKey);
};

// Generates a fresh P-256 server key pair.
ServerKey newServerKey();

// Builds a server key pair from a 32-byte big-endian private scalar. Throws
// std::invalid_argument when the scalar is not a valid P-256 private key.
ServerKey serverKeyFromPrivate(std::span<const uint8_t> privateKey);

// Works out the shared keys with a phone, or nothing when its public key is
// not a canonical base64 uncompressed P-256 point.
std::optional<Agreement> agree(const ServerKey &server, std::string_view phoneKeyBase64, std::string_view id);

// Encrypts one message for a phone with an explicit nonce: standard base64 of
// nonce, ciphertext and authentication tag.
std::string seal(std::string_view secretBase64, std::string_view id, std::string_view plaintext,
                 std::span<const uint8_t> nonce);

// Same as above with a random 12-byte nonce.
std::string seal(std::string_view secretBase64, std::string_view id, std::string_view plaintext);

}  // namespace lazycode::util::push_crypto
