#include "server/auth.hpp"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/sha.h>

#include <chrono>
#include <cstdlib>
#include <functional>
#include <stdexcept>
#include <vector>

#include "util/base64.hpp"

namespace lazycode::server {
namespace {

constexpr const char *SESSION_KEY = "opencode-session-v1";
constexpr const char *FILE_TICKET_KEY = "opencode-machine-file-v1";

std::optional<std::string> passwordOf(const AuthInfo &config) {
  if (!config.password || config.password->empty()) return std::nullopt;
  return config.password;
}

std::string hmacSha256(const std::string &key, const std::string &payload) {
  unsigned char output[EVP_MAX_MD_SIZE];
  unsigned int length = 0;
  if (HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()),
           reinterpret_cast<const unsigned char *>(payload.data()), payload.size(),
           output, &length) == nullptr) {
    throw std::runtime_error("server auth: HMAC failed");
  }
  return std::string(reinterpret_cast<const char *>(output), length);
}

std::string base64url(const std::string &bytes) {
  std::string out = lazycode::util::bytesToBase64(
      std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size()));
  for (char &ch : out) {
    if (ch == '+') ch = '-';
    else if (ch == '/') ch = '_';
  }
  while (!out.empty() && out.back() == '=') out.pop_back();
  return out;
}

bool equalSecret(const std::string &actual, const std::string &expected) {
  unsigned char actualDigest[SHA256_DIGEST_LENGTH];
  unsigned char expectedDigest[SHA256_DIGEST_LENGTH];
  EVP_Digest(actual.data(), actual.size(), actualDigest, nullptr, EVP_sha256(), nullptr);
  EVP_Digest(expected.data(), expected.size(), expectedDigest, nullptr, EVP_sha256(), nullptr);
  return CRYPTO_memcmp(actualDigest, expectedDigest, SHA256_DIGEST_LENGTH) == 0;
}

std::string sign(const std::string &password, const std::string &payload,
                 const char *label = SESSION_KEY) {
  const std::string key = hmacSha256(password, label);
  return base64url(hmacSha256(key, payload));
}

// Returns the token timestamp when the MAC matches, mirroring verifySignature.
std::optional<int64_t> verifySignature(const std::string &token,
                                       const std::string &password,
                                       const std::function<std::string(const std::string &)> &payloadFor,
                                       const char *label = SESSION_KEY) {
  const auto dot = token.find('.');
  if (dot == std::string::npos || token.find('.', dot + 1) != std::string::npos) {
    return std::nullopt;
  }
  const std::string stamp = token.substr(0, dot);
  const std::string actual = token.substr(dot + 1);
  if (stamp.empty()) return std::nullopt;
  for (char ch : stamp) {
    if (ch < '0' || ch > '9') return std::nullopt;
  }
  errno = 0;
  char *end = nullptr;
  const unsigned long long parsed = std::strtoull(stamp.c_str(), &end, 10);
  if (errno == ERANGE || end == stamp.c_str() || *end != '\0') return std::nullopt;
  // Number.isSafeInteger
  if (parsed > 9007199254740991ULL) return std::nullopt;
  const std::string expected = sign(password, payloadFor(stamp), label);
  if (actual.size() != expected.size()) return std::nullopt;
  if (CRYPTO_memcmp(actual.data(), expected.data(), actual.size()) != 0) return std::nullopt;
  return static_cast<int64_t>(parsed);
}

}  // namespace

int64_t currentTimeMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

bool required(const AuthInfo &config) { return passwordOf(config).has_value(); }

bool authorized(const DecodedCredentials &credentials, const AuthInfo &config) {
  const auto expected = passwordOf(config);
  if (!expected) return false;
  if (credentials.username != config.username) return false;
  if (equalSecret(credentials.password, *expected)) return true;
  return verifySession(credentials.password, config);
}

std::optional<std::string> issueSession(const AuthInfo &config, int64_t now) {
  const auto password = passwordOf(config);
  if (!password) return std::nullopt;
  const int64_t stamp = static_cast<int64_t>(now / 1000) + SESSION_COOKIE_SECONDS;
  const std::string text = std::to_string(stamp);
  return text + "." + sign(*password, text);
}

bool verifySession(const std::string &token, const AuthInfo &config) {
  const auto password = passwordOf(config);
  if (!password) return false;
  return verifySignature(token, *password, [](const std::string &stamp) { return stamp; })
      .has_value();
}

std::optional<FileTicket> issueFileTicket(const AuthInfo &config,
                                          const std::string &path,
                                          int64_t now) {
  const auto password = passwordOf(config);
  if (!password) return std::nullopt;
  const int64_t expires = static_cast<int64_t>(now / 1000) + FILE_TICKET_TTL_SECONDS;
  const std::string text = std::to_string(expires);
  return FileTicket{text + "." + sign(*password, text + "\n" + path, FILE_TICKET_KEY),
                    expires * 1000};
}

bool verifyFileTicket(const std::string &ticket, const std::string &path,
                      const AuthInfo &config, int64_t now) {
  const auto password = passwordOf(config);
  if (!password) return false;
  const auto parsed = verifySignature(
      ticket, *password,
      [&path](const std::string &stamp) { return stamp + "\n" + path; }, FILE_TICKET_KEY);
  return parsed.has_value() && *parsed * 1000 > now;
}

}  // namespace lazycode::server
