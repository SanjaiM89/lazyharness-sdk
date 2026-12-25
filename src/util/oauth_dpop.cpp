#include "util/oauth_dpop.hpp"

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/params.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "util/encode.hpp"

namespace lazycode::util::oauth_dpop {
namespace {

using PkeyPtr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
using PkeyCtxPtr = std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)>;
using MdCtxPtr = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
using GroupPtr = std::unique_ptr<EC_GROUP, decltype(&EC_GROUP_free)>;
using PointPtr = std::unique_ptr<EC_POINT, decltype(&EC_POINT_free)>;
using BnPtr = std::unique_ptr<BIGNUM, decltype(&BN_free)>;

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
  if (!context) fail("dpop: keygen context");
  if (EVP_PKEY_keygen_init(context.get()) != 1) fail("dpop: keygen init");
  if (EVP_PKEY_CTX_set_ec_paramgen_curve_nid(context.get(), NID_X9_62_prime256v1) != 1) fail("dpop: select curve");
  EVP_PKEY *raw = nullptr;
  if (EVP_PKEY_keygen(context.get(), &raw) != 1) fail("dpop: keygen");
  return PkeyPtr(raw, EVP_PKEY_free);
}

std::string publicPoint(const EVP_PKEY *key) {
  size_t length = 0;
  if (EVP_PKEY_get_octet_string_param(key, OSSL_PKEY_PARAM_PUB_KEY, nullptr, 0, &length) != 1) {
    fail("dpop: public key size");
  }
  if (length != 65) throw std::runtime_error("dpop: unexpected public key size");
  std::string point(length, '\0');
  if (EVP_PKEY_get_octet_string_param(key, OSSL_PKEY_PARAM_PUB_KEY,
                                     reinterpret_cast<unsigned char *>(point.data()), point.size(), &length) != 1) {
    fail("dpop: public key");
  }
  return point;
}

std::array<uint8_t, 32> privateScalar(const EVP_PKEY *key) {
  BIGNUM *raw = nullptr;
  if (EVP_PKEY_get_bn_param(key, OSSL_PKEY_PARAM_PRIV_KEY, &raw) != 1) fail("dpop: private key");
  BnPtr scalar(raw, BN_free);
  std::array<uint8_t, 32> bytes{};
  if (BN_bn2binpad(scalar.get(), bytes.data(), static_cast<int>(bytes.size())) != static_cast<int>(bytes.size())) {
    throw std::runtime_error("dpop: unexpected private key size");
  }
  return bytes;
}

std::optional<std::string> derivePublicPoint(std::span<const uint8_t> privateKey) {
  if (privateKey.size() != 32) return std::nullopt;
  GroupPtr group(EC_GROUP_new_by_curve_name(NID_X9_62_prime256v1), EC_GROUP_free);
  if (!group) fail("dpop: curve");
  BnPtr scalar(BN_bin2bn(privateKey.data(), 32, nullptr), BN_free);
  if (!scalar) fail("dpop: scalar");
  if (BN_is_zero(scalar.get()) || BN_cmp(scalar.get(), EC_GROUP_get0_order(group.get())) >= 0) return std::nullopt;
  PointPtr point(EC_POINT_new(group.get()), EC_POINT_free);
  if (!point) fail("dpop: point");
  if (EC_POINT_mul(group.get(), point.get(), scalar.get(), nullptr, nullptr, nullptr) != 1) {
    fail("dpop: point multiply");
  }
  std::array<unsigned char, 65> encoded{};
  const size_t length = EC_POINT_point2oct(group.get(), point.get(), POINT_CONVERSION_UNCOMPRESSED, encoded.data(),
                                           encoded.size(), nullptr);
  if (length != encoded.size()) fail("dpop: point encoding");
  return std::string(reinterpret_cast<const char *>(encoded.data()), encoded.size());
}

// OSSL_PARAM_construct_BN expects the scalar in native byte order.
std::vector<unsigned char> nativeBnBytes(std::span<const uint8_t> bigEndian) {
  std::vector<unsigned char> bytes(bigEndian.begin(), bigEndian.end());
  if constexpr (std::endian::native == std::endian::little) std::reverse(bytes.begin(), bytes.end());
  return bytes;
}

PkeyPtr importKeyPair(std::span<const uint8_t> privateKey, std::span<const uint8_t> publicKey) {
  std::vector<unsigned char> priv = nativeBnBytes(privateKey);
  std::vector<unsigned char> pub(publicKey.begin(), publicKey.end());
  char groupName[] = "prime256v1";
  OSSL_PARAM params[4];
  params[0] = OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, groupName, 0);
  params[1] = OSSL_PARAM_construct_BN(OSSL_PKEY_PARAM_PRIV_KEY, priv.data(), priv.size());
  params[2] = OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, pub.data(), pub.size());
  params[3] = OSSL_PARAM_construct_end();
  PkeyCtxPtr context(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr), EVP_PKEY_CTX_free);
  if (!context) fail("dpop: import context");
  if (EVP_PKEY_fromdata_init(context.get()) != 1) fail("dpop: import init");
  EVP_PKEY *raw = nullptr;
  if (EVP_PKEY_fromdata(context.get(), &raw, EVP_PKEY_KEYPAIR, params) != 1) fail("dpop: import");
  return PkeyPtr(raw, EVP_PKEY_free);
}

bool isBase64UrlToken(std::string_view value) {
  for (const char ch : value) {
    const bool ok = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' ||
                    ch == '_';
    if (!ok) return false;
  }
  return value.size() % 4 != 1;
}

std::string decodeCoordinate(std::string_view value, const char *name) {
  if (!isBase64UrlToken(value)) throw std::invalid_argument(std::string("dpop: invalid ") + name);
  std::string decoded;
  try {
    decoded = base64Decode(value);
  } catch (const std::invalid_argument &) {
    throw std::invalid_argument(std::string("dpop: invalid ") + name);
  }
  if (decoded.size() != 32) throw std::invalid_argument(std::string("dpop: invalid ") + name);
  return decoded;
}

PkeyPtr signingKey(const Key &key) {
  if (key.kty != "EC" || key.crv != "P-256") throw std::invalid_argument("dpop: only P-256 EC keys are supported");
  const std::string x = decodeCoordinate(key.x, "x");
  const std::string y = decodeCoordinate(key.y, "y");
  const std::string d = decodeCoordinate(key.d, "d");
  const auto scalar = std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(d.data()), d.size());
  const std::optional<std::string> derived = derivePublicPoint(scalar);
  if (!derived) throw std::invalid_argument("dpop: private key is out of range");
  std::string expected;
  expected.reserve(65);
  expected.push_back('\x04');
  expected += x;
  expected += y;
  if (*derived != expected) throw std::invalid_argument("dpop: private key does not match its public key");
  return importKeyPair(scalar,
                       std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(derived->data()), derived->size()));
}

size_t readDerLength(const std::vector<unsigned char> &data, size_t &position) {
  if (position >= data.size()) throw std::runtime_error("dpop: truncated signature");
  const unsigned char first = data[position++];
  if ((first & 0x80) == 0) return first;
  const size_t count = first & 0x7f;
  if (count == 0 || count > 4 || position + count > data.size()) throw std::runtime_error("dpop: bad signature length");
  size_t length = 0;
  for (size_t index = 0; index < count; index++) length = (length << 8) | data[position++];
  return length;
}

std::array<uint8_t, 32> readInteger(const std::vector<unsigned char> &data, size_t &position, size_t end) {
  if (position >= end || data[position++] != 0x02) throw std::runtime_error("dpop: bad signature integer");
  const size_t length = readDerLength(data, position);
  if (length == 0 || position + length > end) throw std::runtime_error("dpop: bad signature integer length");
  size_t start = position;
  while (length > 1 && start + 1 < position + length && data[start] == 0) start++;
  const size_t significant = position + length - start;
  if (significant > 32) throw std::runtime_error("dpop: signature integer too large");
  std::array<uint8_t, 32> result{};
  std::copy(data.begin() + static_cast<std::ptrdiff_t>(start), data.begin() + static_cast<std::ptrdiff_t>(position + length),
            result.begin() + static_cast<std::ptrdiff_t>(32 - significant));
  position += length;
  return result;
}

std::array<uint8_t, 64> signatureToRaw(const std::vector<unsigned char> &der) {
  if (der.size() < 2 || der[0] != 0x30) throw std::runtime_error("dpop: malformed signature");
  size_t position = 1;
  const size_t length = readDerLength(der, position);
  const size_t end = position + length;
  if (end != der.size()) throw std::runtime_error("dpop: malformed signature length");
  const auto r = readInteger(der, position, end);
  const auto s = readInteger(der, position, end);
  if (position != end) throw std::runtime_error("dpop: trailing signature data");
  std::array<uint8_t, 64> raw{};
  std::copy(r.begin(), r.end(), raw.begin());
  std::copy(s.begin(), s.end(), raw.begin() + 32);
  return raw;
}

std::vector<unsigned char> signDer(EVP_PKEY *key, std::string_view message) {
  MdCtxPtr context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
  if (!context) fail("dpop: sign context");
  if (EVP_DigestSignInit(context.get(), nullptr, EVP_sha256(), nullptr, key) != 1) fail("dpop: sign init");
  size_t length = 0;
  const auto *bytes = reinterpret_cast<const unsigned char *>(message.data());
  if (EVP_DigestSign(context.get(), nullptr, &length, bytes, message.size()) != 1) fail("dpop: sign size");
  std::vector<unsigned char> signature(length);
  if (EVP_DigestSign(context.get(), signature.data(), &length, bytes, message.size()) != 1) fail("dpop: sign");
  signature.resize(length);
  return signature;
}

struct ParsedUrl {
  std::string origin;
  std::string pathname;
};

bool isSpecialScheme(std::string_view scheme) {
  return scheme == "http" || scheme == "https" || scheme == "ws" || scheme == "wss" || scheme == "ftp";
}

std::string normalizePath(std::string_view path) {
  if (path.empty()) return "/";
  std::vector<std::string> segments;
  size_t start = path.front() == '/' ? 1 : 0;
  while (true) {
    const size_t slash = path.find('/', start);
    const bool last = slash == std::string_view::npos;
    const std::string segment(path.substr(start, last ? std::string_view::npos : slash - start));
    if (segment == ".") {
      if (last) segments.emplace_back();
    } else if (segment == "..") {
      if (!segments.empty()) segments.pop_back();
      if (last) segments.emplace_back();
    } else {
      segments.push_back(segment);
    }
    if (last) break;
    start = slash + 1;
  }
  std::string result = "/";
  for (size_t index = 0; index < segments.size(); index++) {
    if (index != 0) result.push_back('/');
    result += segments[index];
  }
  return result;
}

std::string lowerAscii(std::string_view value) {
  std::string out(value);
  for (char &ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return out;
}

ParsedUrl parseUrl(std::string_view raw) {
  // The URL parser strips leading/trailing C0 controls and spaces and removes
  // embedded ASCII tab/newline characters.
  size_t begin = 0;
  size_t end = raw.size();
  while (begin < end && static_cast<unsigned char>(raw[begin]) <= 0x20) begin++;
  while (end > begin && static_cast<unsigned char>(raw[end - 1]) <= 0x20) end--;
  std::string input;
  input.reserve(end - begin);
  for (size_t index = begin; index < end; index++) {
    const char ch = raw[index];
    if (ch != '\t' && ch != '\n' && ch != '\r') input.push_back(ch);
  }
  const size_t colon = input.find(':');
  if (colon == std::string::npos || colon == 0) throw std::invalid_argument("Invalid URL");
  std::string scheme = lowerAscii(std::string_view(input).substr(0, colon));
  for (size_t index = 0; index < scheme.size(); index++) {
    const char ch = scheme[index];
    const bool alpha = ch >= 'a' && ch <= 'z';
    const bool digit = ch >= '0' && ch <= '9';
    if (index == 0 ? !alpha : !(alpha || digit || ch == '+' || ch == '-' || ch == '.')) {
      throw std::invalid_argument("Invalid URL");
    }
  }
  const bool special = isSpecialScheme(scheme);
  size_t position = colon + 1;
  if (!special) throw std::invalid_argument("Invalid URL");
  while (position < input.size() && (input[position] == '/' || input[position] == '\\')) position++;
  const size_t authorityStart = position;
  while (position < input.size() && input[position] != '/' && input[position] != '\\' && input[position] != '?' &&
         input[position] != '#') {
    position++;
  }
  std::string authority = input.substr(authorityStart, position - authorityStart);
  const size_t at = authority.rfind('@');
  if (at != std::string::npos) authority.erase(0, at + 1);
  if (authority.empty()) throw std::invalid_argument("Invalid URL");

  std::string host;
  std::string port;
  if (authority.front() == '[') {
    const size_t close = authority.find(']');
    if (close == std::string::npos) throw std::invalid_argument("Invalid URL");
    host = lowerAscii(std::string_view(authority).substr(0, close + 1));
    if (close + 1 < authority.size()) {
      if (authority[close + 1] != ':') throw std::invalid_argument("Invalid URL");
      port = authority.substr(close + 2);
    }
  } else {
    const size_t portColon = authority.rfind(':');
    if (portColon != std::string::npos && authority.find(':') == portColon) {
      host = lowerAscii(std::string_view(authority).substr(0, portColon));
      port = authority.substr(portColon + 1);
    } else if (authority.find(':') != std::string::npos) {
      throw std::invalid_argument("Invalid URL");
    } else {
      host = lowerAscii(authority);
    }
  }
  if (host.empty()) throw std::invalid_argument("Invalid URL");
  if (!port.empty()) {
    for (const char ch : port) {
      if (ch < '0' || ch > '9') throw std::invalid_argument("Invalid URL");
    }
    size_t consumed = 0;
    unsigned long value = 0;
    try {
      value = std::stoul(port, &consumed, 10);
    } catch (const std::exception &) {
      throw std::invalid_argument("Invalid URL");
    }
    if (consumed != port.size() || value > 65535) throw std::invalid_argument("Invalid URL");
    const std::string defaultPort = scheme == "http" || scheme == "ws" ? "80"
                                   : scheme == "https" || scheme == "wss" ? "443"
                                                                         : "21";
    if (std::to_string(value) == defaultPort) port.clear();
    else port = std::to_string(value);
  }

  size_t pathStart = position;
  std::string path;
  while (position < input.size() && input[position] != '?' && input[position] != '#') position++;
  if (pathStart < position) path = input.substr(pathStart, position - pathStart);
  for (char &ch : path) {
    if (ch == '\\') ch = '/';
  }
  const std::string pathname = normalizePath(path);
  std::string origin = scheme + "://" + host;
  if (!port.empty()) origin += ":" + port;
  return ParsedUrl{.origin = std::move(origin), .pathname = pathname};
}

std::string encodeJson(const nlohmann::ordered_json &value) { return base64Encode(value.dump()); }

}  // namespace

Key key() {
  PkeyPtr pkey = generateP256();
  const std::string point = publicPoint(pkey.get());
  const std::array<uint8_t, 32> scalar = privateScalar(pkey.get());
  const auto encodePart = [](const char *data, size_t size) {
    return base64Encode(std::string_view(data, size));
  };
  Key result;
  result.kty = "EC";
  result.crv = "P-256";
  result.x = encodePart(point.data() + 1, 32);
  result.y = encodePart(point.data() + 33, 32);
  result.d = encodePart(reinterpret_cast<const char *>(scalar.data()), scalar.size());
  return result;
}

std::string proof(const ProofInput &input) {
  PkeyPtr pkey = signingKey(input.key);
  const ParsedUrl url = parseUrl(input.url);

  nlohmann::ordered_json jwk;
  jwk["kty"] = input.key.kty;
  jwk["crv"] = input.key.crv;
  jwk["x"] = input.key.x;
  jwk["y"] = input.key.y;

  nlohmann::ordered_json header;
  header["typ"] = "dpop+jwt";
  header["alg"] = "ES256";
  header["jwk"] = jwk;

  nlohmann::ordered_json claims;
  claims["jti"] = input.jti;
  claims["htm"] = "POST";
  claims["htu"] = url.origin + url.pathname;
  claims["iat"] = input.iat;
  if (input.nonce && !input.nonce->empty()) claims["nonce"] = *input.nonce;

  const std::string signing = encodeJson(header) + "." + encodeJson(claims);
  const std::array<uint8_t, 64> raw = signatureToRaw(signDer(pkey.get(), signing));
  return signing + "." + base64Encode(std::string_view(reinterpret_cast<const char *>(raw.data()), raw.size()));
}

}  // namespace lazycode::util::oauth_dpop
