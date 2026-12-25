#include "util/push_crypto.hpp"

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/params.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "util/base64.hpp"

namespace lazycode::util::push_crypto {
namespace {

using PkeyPtr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
using PkeyCtxPtr = std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)>;
using CipherCtxPtr = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;

[[noreturn]] void fail(const char *what) {
  const unsigned long code = ERR_get_error();
  std::string message(what);
  if (code != 0) {
    char buffer[256];
    ERR_error_string_n(code, buffer, sizeof(buffer));
    message += ": ";
    message += buffer;
  }
  throw std::runtime_error(message);
}

PkeyPtr generateP256() {
  PkeyCtxPtr context(EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr), EVP_PKEY_CTX_free);
  if (!context) fail("push crypto: keygen context");
  if (EVP_PKEY_keygen_init(context.get()) != 1) fail("push crypto: keygen init");
  if (EVP_PKEY_CTX_set_ec_paramgen_curve_nid(context.get(), NID_X9_62_prime256v1) != 1) {
    fail("push crypto: select curve");
  }
  EVP_PKEY *raw = nullptr;
  if (EVP_PKEY_keygen(context.get(), &raw) != 1) fail("push crypto: keygen");
  return PkeyPtr(raw, EVP_PKEY_free);
}

std::string publicPoint(const EVP_PKEY *key) {
  size_t length = 0;
  if (EVP_PKEY_get_octet_string_param(key, OSSL_PKEY_PARAM_PUB_KEY, nullptr, 0, &length) != 1) {
    fail("push crypto: public key size");
  }
  if (length != 65) throw std::runtime_error("push crypto: unexpected public key size");
  std::string point(length, '\0');
  if (EVP_PKEY_get_octet_string_param(key, OSSL_PKEY_PARAM_PUB_KEY,
                                     reinterpret_cast<unsigned char *>(point.data()), point.size(), &length) != 1) {
    fail("push crypto: public key");
  }
  return point;
}

// Computes d * G for a 32-byte big-endian scalar. Returns nullopt when the
// scalar is out of range.
std::optional<std::string> derivePublicPoint(std::span<const uint8_t> privateKey) {
  if (privateKey.size() != 32) return std::nullopt;
  std::unique_ptr<EC_GROUP, decltype(&EC_GROUP_free)> group(
      EC_GROUP_new_by_curve_name(NID_X9_62_prime256v1), EC_GROUP_free);
  if (!group) fail("push crypto: curve");
  std::unique_ptr<BIGNUM, decltype(&BN_free)> scalar(BN_bin2bn(privateKey.data(), 32, nullptr), BN_free);
  if (!scalar) fail("push crypto: scalar");
  if (BN_is_zero(scalar.get()) || BN_cmp(scalar.get(), EC_GROUP_get0_order(group.get())) >= 0) return std::nullopt;
  std::unique_ptr<EC_POINT, decltype(&EC_POINT_free)> point(EC_POINT_new(group.get()), EC_POINT_free);
  if (!point) fail("push crypto: point");
  if (EC_POINT_mul(group.get(), point.get(), scalar.get(), nullptr, nullptr, nullptr) != 1) {
    fail("push crypto: point multiply");
  }
  std::array<unsigned char, 65> encoded{};
  const size_t length = EC_POINT_point2oct(group.get(), point.get(), POINT_CONVERSION_UNCOMPRESSED, encoded.data(),
                                           encoded.size(), nullptr);
  if (length != encoded.size()) fail("push crypto: point encoding");
  return std::string(reinterpret_cast<const char *>(encoded.data()), encoded.size());
}

// OSSL_PARAM_construct_BN expects the scalar in native byte order.
std::vector<unsigned char> nativeBnBytes(std::span<const uint8_t> bigEndian) {
  std::vector<unsigned char> bytes(bigEndian.begin(), bigEndian.end());
  if constexpr (std::endian::native == std::endian::little) std::reverse(bytes.begin(), bytes.end());
  return bytes;
}

// Builds an EVP key from a private scalar and matching uncompressed point.
PkeyPtr importKeyPair(std::span<const uint8_t> privateKey, std::span<const uint8_t> publicKey) {
  if (privateKey.size() != 32 || publicKey.size() != 65) {
    throw std::invalid_argument("push crypto: invalid P-256 key");
  }
  std::vector<unsigned char> priv = nativeBnBytes(privateKey);
  std::vector<unsigned char> pub(publicKey.begin(), publicKey.end());
  char groupName[] = "prime256v1";
  OSSL_PARAM params[4];
  params[0] = OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, groupName, 0);
  params[1] = OSSL_PARAM_construct_BN(OSSL_PKEY_PARAM_PRIV_KEY, priv.data(), priv.size());
  params[2] = OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, pub.data(), pub.size());
  params[3] = OSSL_PARAM_construct_end();
  PkeyCtxPtr context(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr), EVP_PKEY_CTX_free);
  if (!context) fail("push crypto: import context");
  if (EVP_PKEY_fromdata_init(context.get()) != 1) fail("push crypto: import init");
  EVP_PKEY *raw = nullptr;
  if (EVP_PKEY_fromdata(context.get(), &raw, EVP_PKEY_KEYPAIR, params) != 1) fail("push crypto: import");
  return PkeyPtr(raw, EVP_PKEY_free);
}

std::optional<PkeyPtr> importPublicPoint(const std::string &point) {
  if (point.size() != 65 || static_cast<unsigned char>(point[0]) != 4) return std::nullopt;
  std::vector<unsigned char> pub(point.begin(), point.end());
  char groupName[] = "prime256v1";
  OSSL_PARAM params[3];
  params[0] = OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, groupName, 0);
  params[1] = OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, pub.data(), pub.size());
  params[2] = OSSL_PARAM_construct_end();
  PkeyCtxPtr context(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr), EVP_PKEY_CTX_free);
  if (!context) return std::nullopt;
  if (EVP_PKEY_fromdata_init(context.get()) != 1) return std::nullopt;
  EVP_PKEY *raw = nullptr;
  if (EVP_PKEY_fromdata(context.get(), &raw, EVP_PKEY_PUBLIC_KEY, params) != 1) return std::nullopt;
  PkeyPtr peer(raw, EVP_PKEY_free);
  PkeyCtxPtr check(EVP_PKEY_CTX_new(peer.get(), nullptr), EVP_PKEY_CTX_free);
  if (!check || EVP_PKEY_public_check(check.get()) != 1) {
    ERR_clear_error();
    return std::nullopt;
  }
  return std::optional<PkeyPtr>(std::move(peer));
}

std::vector<uint8_t> hmacSha256(std::span<const uint8_t> key, std::span<const uint8_t> data) {
  unsigned char output[EVP_MAX_MD_SIZE];
  unsigned int length = 0;
  if (HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()), data.data(), data.size(), output, &length) ==
      nullptr) {
    fail("push crypto: HMAC");
  }
  return std::vector<uint8_t>(output, output + length);
}

std::vector<uint8_t> hkdfSha256(std::span<const uint8_t> inputKeyMaterial, std::string_view salt,
                                std::string_view info, size_t length) {
  const auto saltBytes = std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(salt.data()), salt.size());
  const std::vector<uint8_t> prk = hmacSha256(saltBytes, inputKeyMaterial);
  std::vector<uint8_t> output;
  output.reserve(length);
  std::vector<uint8_t> block;
  uint8_t counter = 1;
  while (output.size() < length) {
    std::vector<uint8_t> input = block;
    input.insert(input.end(), info.begin(), info.end());
    input.push_back(counter);
    block = hmacSha256(prk, input);
    const size_t take = std::min(block.size(), length - output.size());
    output.insert(output.end(), block.begin(), block.begin() + static_cast<std::ptrdiff_t>(take));
    counter++;
  }
  return output;
}

std::vector<uint8_t> decodeSecret(std::string_view secretBase64) {
  std::vector<uint8_t> secret;
  try {
    secret = base64ToBytes(secretBase64);
  } catch (const std::invalid_argument &) {
    throw std::invalid_argument("push crypto: invalid base64 secret");
  }
  if (secret.size() != 32) throw std::invalid_argument("push crypto: secret must be 32 bytes");
  return secret;
}

std::string sealBytes(std::span<const uint8_t> secret, std::string_view id, std::string_view plaintext,
                      std::span<const uint8_t> nonce) {
  if (nonce.empty() || nonce.size() > static_cast<size_t>(INT_MAX)) {
    throw std::invalid_argument("push crypto: invalid nonce length");
  }
  CipherCtxPtr context(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
  if (!context) fail("push crypto: cipher context");
  if (EVP_EncryptInit_ex(context.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1) {
    fail("push crypto: cipher init");
  }
  if (EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(nonce.size()), nullptr) != 1) {
    fail("push crypto: nonce length");
  }
  if (EVP_EncryptInit_ex(context.get(), nullptr, nullptr, secret.data(), nonce.data()) != 1) {
    fail("push crypto: key init");
  }
  const std::string aad = std::string(CONTEXT) + ":" + std::string(id);
  int length = 0;
  if (EVP_EncryptUpdate(context.get(), nullptr, &length, reinterpret_cast<const unsigned char *>(aad.data()),
                        static_cast<int>(aad.size())) != 1) {
    fail("push crypto: aad");
  }
  std::vector<unsigned char> ciphertext(plaintext.size() + 16);
  int written = 0;
  if (!plaintext.empty()) {
    if (EVP_EncryptUpdate(context.get(), ciphertext.data(), &written,
                          reinterpret_cast<const unsigned char *>(plaintext.data()),
                          static_cast<int>(plaintext.size())) != 1) {
      fail("push crypto: encrypt");
    }
  }
  int finalBytes = 0;
  if (EVP_EncryptFinal_ex(context.get(), ciphertext.data() + written, &finalBytes) != 1) {
    fail("push crypto: encrypt final");
  }
  ciphertext.resize(static_cast<size_t>(written + finalBytes));
  std::array<unsigned char, 16> tag{};
  if (EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_GET_TAG, static_cast<int>(tag.size()), tag.data()) != 1) {
    fail("push crypto: auth tag");
  }
  std::vector<uint8_t> box;
  box.reserve(nonce.size() + ciphertext.size() + tag.size());
  box.insert(box.end(), nonce.begin(), nonce.end());
  box.insert(box.end(), ciphertext.begin(), ciphertext.end());
  box.insert(box.end(), tag.begin(), tag.end());
  return bytesToBase64(box);
}

}  // namespace

struct ServerKey::Impl {
  PkeyPtr key;
  std::string publicKey;

  explicit Impl(PkeyPtr value) : key(std::move(value)), publicKey(publicPoint(key.get())) {}
};

ServerKey::ServerKey() : impl_(std::make_unique<Impl>(generateP256())) {}

ServerKey::ServerKey(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

ServerKey::~ServerKey() = default;

ServerKey::ServerKey(ServerKey &&) noexcept = default;

ServerKey &ServerKey::operator=(ServerKey &&) noexcept = default;

std::string ServerKey::publicKeyBase64() const {
  return bytesToBase64(std::span<const uint8_t>(
      reinterpret_cast<const uint8_t *>(impl_->publicKey.data()), impl_->publicKey.size()));
}

ServerKey newServerKey() { return ServerKey(); }

ServerKey serverKeyFromPrivate(std::span<const uint8_t> privateKey) {
  const std::optional<std::string> publicKey = derivePublicPoint(privateKey);
  if (!publicKey) throw std::invalid_argument("push crypto: invalid P-256 private key");
  PkeyPtr key = importKeyPair(privateKey, std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(publicKey->data()),
                                                                 publicKey->size()));
  auto impl = std::make_unique<ServerKey::Impl>(std::move(key));
  return ServerKey(std::move(impl));
}

std::optional<Agreement> agree(const ServerKey &server, std::string_view phoneKeyBase64, std::string_view id) {
  std::vector<uint8_t> phoneBytes;
  try {
    phoneBytes = base64ToBytes(phoneKeyBase64);
  } catch (const std::invalid_argument &) {
    return std::nullopt;
  }
  if (bytesToBase64(phoneBytes) != std::string(phoneKeyBase64)) return std::nullopt;
  if (phoneBytes.size() != 65 || phoneBytes[0] != 4) return std::nullopt;
  const std::string phonePoint(reinterpret_cast<const char *>(phoneBytes.data()), phoneBytes.size());
  std::optional<PkeyPtr> peer;
  try {
    peer = importPublicPoint(phonePoint);
  } catch (const std::exception &) {
    ERR_clear_error();
    return std::nullopt;
  }
  if (!peer) return std::nullopt;

  PkeyCtxPtr context(EVP_PKEY_CTX_new(server.impl_->key.get(), nullptr), EVP_PKEY_CTX_free);
  if (!context) return std::nullopt;
  if (EVP_PKEY_derive_init(context.get()) != 1) {
    ERR_clear_error();
    return std::nullopt;
  }
  if (EVP_PKEY_derive_set_peer(context.get(), peer->get()) != 1) {
    ERR_clear_error();
    return std::nullopt;
  }
  size_t length = 0;
  if (EVP_PKEY_derive(context.get(), nullptr, &length) != 1) {
    ERR_clear_error();
    return std::nullopt;
  }
  std::string shared(length, '\0');
  if (EVP_PKEY_derive(context.get(), reinterpret_cast<unsigned char *>(shared.data()), &length) != 1) {
    ERR_clear_error();
    return std::nullopt;
  }
  shared.resize(length);
  const std::vector<uint8_t> secretBytes =
      hkdfSha256(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(shared.data()), shared.size()), id,
                 CONTEXT, 32);
  return Agreement{
      .serverKey = bytesToBase64(std::span<const uint8_t>(
          reinterpret_cast<const uint8_t *>(server.impl_->publicKey.data()), server.impl_->publicKey.size())),
      .secret = bytesToBase64(secretBytes),
  };
}

std::string seal(std::string_view secretBase64, std::string_view id, std::string_view plaintext,
                 std::span<const uint8_t> nonce) {
  const std::vector<uint8_t> secret = decodeSecret(secretBase64);
  return sealBytes(secret, id, plaintext, nonce);
}

std::string seal(std::string_view secretBase64, std::string_view id, std::string_view plaintext) {
  const std::vector<uint8_t> secret = decodeSecret(secretBase64);
  std::array<uint8_t, 12> nonce{};
  if (RAND_bytes(nonce.data(), static_cast<int>(nonce.size())) != 1) fail("push crypto: random nonce");
  return sealBytes(secret, id, plaintext, nonce);
}

}  // namespace lazycode::util::push_crypto
