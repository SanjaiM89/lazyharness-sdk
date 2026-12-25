#include <catch2/catch_test_macros.hpp>

#include <openssl/core_names.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/params.h>

#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "util/base64.hpp"
#include "util/encode.hpp"
#include "util/oauth_dpop.hpp"

using namespace lazycode::util;
using namespace lazycode::util::oauth_dpop;

namespace {

// P-256 private scalar 1: the public point is the standard generator.
Key generatorKey() {
  return Key{
      .kty = "EC",
      .crv = "P-256",
      .x = "axfR8uEsQkf4vOblY6RA8ncDfYEt6zOg9KE5RdiYwpY",
      .y = "T-NC4v4af5uO5-tKfA-eFivOM1drMV7Oy7ZAaDe_UfU",
      .d = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAE",
  };
}

std::string decodeText(std::string_view encoded) { return base64Decode(encoded); }

struct VerifiedProof {
  nlohmann::json header;
  nlohmann::json claims;
  std::string headerText;
};

std::vector<unsigned char> encodeInteger(const uint8_t *bytes, size_t size) {
  size_t start = 0;
  while (size - start > 1 && bytes[start] == 0) start++;
  std::vector<unsigned char> result;
  if ((bytes[start] & 0x80) != 0) result.push_back(0);
  result.insert(result.end(), bytes + start, bytes + size);
  return result;
}

std::vector<unsigned char> rawToDer(const std::vector<uint8_t> &raw) {
  REQUIRE(raw.size() == 64);
  std::vector<unsigned char> r = encodeInteger(raw.data(), 32);
  std::vector<unsigned char> s = encodeInteger(raw.data() + 32, 32);
  std::vector<unsigned char> body;
  body.push_back(0x02);
  body.push_back(static_cast<unsigned char>(r.size()));
  body.insert(body.end(), r.begin(), r.end());
  body.push_back(0x02);
  body.push_back(static_cast<unsigned char>(s.size()));
  body.insert(body.end(), s.begin(), s.end());
  std::vector<unsigned char> der;
  der.push_back(0x30);
  der.push_back(static_cast<unsigned char>(body.size()));
  der.insert(der.end(), body.begin(), body.end());
  return der;
}

std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> publicKeyFromJwk(const nlohmann::json &jwk) {
  const std::string x = base64Decode(jwk.at("x").get<std::string>());
  const std::string y = base64Decode(jwk.at("y").get<std::string>());
  REQUIRE(x.size() == 32);
  REQUIRE(y.size() == 32);
  std::vector<unsigned char> point;
  point.reserve(65);
  point.push_back(4);
  point.insert(point.end(), x.begin(), x.end());
  point.insert(point.end(), y.begin(), y.end());
  char groupName[] = "prime256v1";
  OSSL_PARAM params[3];
  params[0] = OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME, groupName, 0);
  params[1] = OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, point.data(), point.size());
  params[2] = OSSL_PARAM_construct_end();
  std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> context(EVP_PKEY_CTX_new_from_name(nullptr, "EC", nullptr),
                                                                     EVP_PKEY_CTX_free);
  REQUIRE(context != nullptr);
  REQUIRE(EVP_PKEY_fromdata_init(context.get()) == 1);
  EVP_PKEY *raw = nullptr;
  REQUIRE(EVP_PKEY_fromdata(context.get(), &raw, EVP_PKEY_PUBLIC_KEY, params) == 1);
  return std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>(raw, EVP_PKEY_free);
}

VerifiedProof verifyProof(const std::string &proof) {
  const size_t firstDot = proof.find('.');
  REQUIRE(firstDot != std::string::npos);
  const size_t secondDot = proof.find('.', firstDot + 1);
  REQUIRE(secondDot != std::string::npos);
  REQUIRE(proof.find('.', secondDot + 1) == std::string::npos);
  const std::string headerEncoded = proof.substr(0, firstDot);
  const std::string payloadEncoded = proof.substr(firstDot + 1, secondDot - firstDot - 1);
  const std::string signatureEncoded = proof.substr(secondDot + 1);

  const std::string headerText = decodeText(headerEncoded);
  const std::string payloadText = decodeText(payloadEncoded);
  const nlohmann::json header = nlohmann::json::parse(headerText);
  const nlohmann::json claims = nlohmann::json::parse(payloadText);

  CHECK(header.at("typ") == "dpop+jwt");
  CHECK(header.at("alg") == "ES256");
  CHECK(header.at("jwk").size() == 4);
  CHECK(header.at("jwk").contains("kty"));
  CHECK(header.at("jwk").contains("crv"));
  CHECK(header.at("jwk").contains("x"));
  CHECK(header.at("jwk").contains("y"));
  CHECK_FALSE(header.at("jwk").contains("d"));

  const auto key = publicKeyFromJwk(header.at("jwk"));
  std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
  REQUIRE(context != nullptr);
  REQUIRE(EVP_DigestVerifyInit(context.get(), nullptr, EVP_sha256(), nullptr, key.get()) == 1);
  const std::string signing = headerEncoded + "." + payloadEncoded;
  const std::string signature = base64Decode(signatureEncoded);
  const std::vector<uint8_t> signatureBytes(signature.begin(), signature.end());
  const std::vector<unsigned char> der = rawToDer(signatureBytes);
  const int verified = EVP_DigestVerify(context.get(), der.data(), der.size(),
                                        reinterpret_cast<const unsigned char *>(signing.data()), signing.size());
  CHECK(verified == 1);
  return VerifiedProof{.header = header, .claims = claims, .headerText = headerText};
}

}  // namespace

TEST_CASE("DPoP key makes a P-256 JWK that signs verifiable proofs") {
  const Key keyOne = key();
  const Key keyTwo = key();
  CHECK(keyOne.kty == "EC");
  CHECK(keyOne.crv == "P-256");
  CHECK(base64Decode(keyOne.x).size() == 32);
  CHECK(base64Decode(keyOne.y).size() == 32);
  CHECK(base64Decode(keyOne.d).size() == 32);
  CHECK(base64Decode(keyOne.d) != base64Decode(keyTwo.d));
  CHECK(keyOne.x != keyTwo.x);
  CHECK(keyOne != keyTwo);

  const VerifiedProof verified =
      verifyProof(proof(ProofInput{.key = keyOne, .url = "https://oauth2.googleapis.com/token", .jti = "jti-1",
                                    .iat = 1700000000}));
  CHECK(verified.header.at("jwk").at("x") == keyOne.x);
  CHECK(verified.header.at("jwk").at("y") == keyOne.y);
  CHECK(verified.claims.at("jti") == "jti-1");
  CHECK(verified.claims.at("htm") == "POST");
  CHECK(verified.claims.at("htu") == "https://oauth2.googleapis.com/token");
  CHECK(verified.claims.at("iat") == 1700000000);
  CHECK_FALSE(verified.claims.contains("nonce"));
}

TEST_CASE("DPoP proof signs ES256 and strips query and fragment from htu") {
  const VerifiedProof verified =
      verifyProof(proof(ProofInput{.key = generatorKey(),
                                    .url = "https://Example.COM:443/oauth/token/path?code=1#fragment",
                                    .jti = "abc", .iat = 1700000123}));
  // The header is compact with only the public JWK members, in upstream order.
  CHECK(verified.headerText ==
        "{\"typ\":\"dpop+jwt\",\"alg\":\"ES256\",\"jwk\":{\"kty\":\"EC\",\"crv\":\"P-256\",\"x\":\"axfR8uEsQkf4vOblY6RA8ncDfYEt6zOg9KE5RdiYwpY\","
        "\"y\":\"T-NC4v4af5uO5-tKfA-eFivOM1drMV7Oy7ZAaDe_UfU\"}}");
  CHECK(verified.claims.size() == 4);
  CHECK(verified.claims.at("jti") == "abc");
  CHECK(verified.claims.at("htm") == "POST");
  CHECK(verified.claims.at("htu") == "https://example.com/oauth/token/path");
  CHECK(verified.claims.at("iat") == 1700000123);
}

TEST_CASE("DPoP proof includes nonce only when present and normalizes URLs") {
  const Key signingKey = generatorKey();
  const VerifiedProof withNonce =
      verifyProof(proof(ProofInput{.key = signingKey, .url = "https://oauth2.googleapis.com/token?x=1",
                                    .jti = "refresh", .iat = 10, .nonce = "nonce-1"}));
  CHECK(withNonce.claims.at("nonce") == "nonce-1");
  CHECK(withNonce.claims.at("htu") == "https://oauth2.googleapis.com/token");
  CHECK(withNonce.claims.size() == 5);

  const VerifiedProof emptyNonce =
      verifyProof(proof(ProofInput{.key = signingKey, .url = "https://oauth2.googleapis.com/token",
                                    .jti = "refresh", .iat = 10, .nonce = ""}));
  CHECK_FALSE(emptyNonce.claims.contains("nonce"));

  const VerifiedProof portAndEmptyPath =
      verifyProof(proof(ProofInput{.key = signingKey, .url = "https://oauth2.googleapis.com:8443?x=1#f",
                                    .jti = "a", .iat = 11}));
  CHECK(portAndEmptyPath.claims.at("htu") == "https://oauth2.googleapis.com:8443/");

  const VerifiedProof defaultPort =
      verifyProof(proof(ProofInput{.key = signingKey, .url = "http://oauth2.googleapis.com:80/a/../token?x",
                                    .jti = "b", .iat = 12}));
  CHECK(defaultPort.claims.at("htu") == "http://oauth2.googleapis.com/token");
}

TEST_CASE("DPoP proof rejects invalid keys and URLs") {
  const ProofInput base{.key = generatorKey(), .url = "https://example.com/token", .jti = "id", .iat = 1};

  ProofInput swapped = base;
  swapped.key.x = base.key.y;
  swapped.key.y = base.key.x;
  CHECK_THROWS_AS(proof(swapped), std::invalid_argument);

  ProofInput wrongKind = base;
  wrongKind.key.kty = "RSA";
  CHECK_THROWS_AS(proof(wrongKind), std::invalid_argument);

  ProofInput wrongCurve = base;
  wrongCurve.key.crv = "P-384";
  CHECK_THROWS_AS(proof(wrongCurve), std::invalid_argument);

  ProofInput badCoordinate = base;
  badCoordinate.key.x = "not*base64";
  CHECK_THROWS_AS(proof(badCoordinate), std::invalid_argument);

  ProofInput shortCoordinate = base;
  shortCoordinate.key.d = "AA";
  CHECK_THROWS_AS(proof(shortCoordinate), std::invalid_argument);

  ProofInput badUrl = base;
  badUrl.url = "not a url";
  CHECK_THROWS_AS(proof(badUrl), std::invalid_argument);
  badUrl.url = "";
  CHECK_THROWS_AS(proof(badUrl), std::invalid_argument);
  badUrl.url = "https://example.com:99999/token";
  CHECK_THROWS_AS(proof(badUrl), std::invalid_argument);
  badUrl.url = "https://example.com:abc/token";
  CHECK_THROWS_AS(proof(badUrl), std::invalid_argument);
}
