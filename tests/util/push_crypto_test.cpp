#include <catch2/catch_test_macros.hpp>

#include <openssl/evp.h>

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "util/base64.hpp"
#include "util/push_crypto.hpp"

using namespace lazycode::util;
using namespace lazycode::util::push_crypto;

namespace {

std::array<uint8_t, 32> scalarWithLast(uint8_t last) {
  std::array<uint8_t, 32> bytes{};
  bytes[31] = last;
  return bytes;
}

std::string openBox(std::string_view secretBase64, std::string_view id, std::string_view boxBase64) {
  const std::vector<uint8_t> key = base64ToBytes(secretBase64);
  const std::vector<uint8_t> box = base64ToBytes(boxBase64);
  REQUIRE(key.size() == 32);
  REQUIRE(box.size() >= 12 + 16);
  const unsigned char *nonce = box.data();
  const unsigned char *ciphertext = box.data() + 12;
  const int ciphertextLength = static_cast<int>(box.size() - 12 - 16);
  const unsigned char *tag = box.data() + box.size() - 16;

  EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
  REQUIRE(ctx != nullptr);
  REQUIRE(EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr, nullptr, nullptr) == 1);
  REQUIRE(EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, 12, nullptr) == 1);
  REQUIRE(EVP_DecryptInit_ex(ctx, nullptr, nullptr, key.data(), nonce) == 1);
  const std::string aad = std::string(CONTEXT) + ":" + std::string(id);
  int written = 0;
  REQUIRE(EVP_DecryptUpdate(ctx, nullptr, &written, reinterpret_cast<const unsigned char *>(aad.data()),
                            static_cast<int>(aad.size())) == 1);
  std::vector<unsigned char> plaintext(static_cast<size_t>(ciphertextLength) + 1);
  REQUIRE(EVP_DecryptUpdate(ctx, plaintext.data(), &written, ciphertext, ciphertextLength) == 1);
  int finalBytes = 0;
  REQUIRE(EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, const_cast<unsigned char *>(tag)) == 1);
  REQUIRE(EVP_DecryptFinal_ex(ctx, plaintext.data() + written, &finalBytes) == 1);
  EVP_CIPHER_CTX_free(ctx);
  return std::string(reinterpret_cast<const char *>(plaintext.data()), static_cast<size_t>(written + finalBytes));
}

}  // namespace

TEST_CASE("push crypto seals the same box as the Android app for its known keys") {
  ServerKey server = serverKeyFromPrivate(scalarWithLast(2));
  CHECK(server.publicKeyBase64() ==
        "BHzyexiNA09+ilI4AwS1GsPAiWnid/IbNaYLSPxHZpl4B3dVENuO0EApPZrGn3Qw27p9reY86YIpngS3nSJ4c9E=");
  ServerKey phone = serverKeyFromPrivate(scalarWithLast(1));
  const std::string phoneKey =
      "BGsX0fLhLEJH+Lzm5WOkQPJ3A32BLeszoPShOUXYmMKWT+NC4v4af5uO5+tKfA+eFivOM1drMV7Oy7ZAaDe/UfU=";
  CHECK(phone.publicKeyBase64() == phoneKey);

  const std::string ref = "12345678-1234-1234-1234-123456789abc";
  const auto agreement = agree(server, phoneKey, ref);
  REQUIRE(agreement.has_value());
  CHECK(agreement->serverKey == server.publicKeyBase64());
  CHECK(agreement->secret == "XeQV4qPywru4ldvSPhgNC6AWCgUgALyk7YOmCO06d0k=");

  const auto reverse = agree(phone, agreement->serverKey, ref);
  REQUIRE(reverse.has_value());
  CHECK(reverse->serverKey == phoneKey);
  CHECK(reverse->secret == agreement->secret);

  const std::string plaintext =
      "{\"title\":\"Ready \xE2\x9C\x93\",\"body\":\"A private result.\",\"sessionID\":\"ses_interop\",\"status\":"
      "\"succeeded\"}";
  const std::array<uint8_t, 12> nonce = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
  const std::string box = seal(agreement->secret, ref, plaintext, nonce);
  CHECK(box ==
        "AAECAwQFBgcICQoLC4dJyQruN1/zqsh/R/xDql8IOBGM6LrqRHv2TWWhg6SckoCRnM4Via3Ut8PuKBcnmgv5Cdv/yeOoUC/"
        "38P5ewf6O/jRfz49VMw8i4VvesvFmd8H8cN/N/YKJw2fd/yHT3bVOTwVKrJEpuEP3ljI3");
  CHECK(openBox(agreement->secret, ref, box) == plaintext);
}

TEST_CASE("push crypto rejects phone keys that are not canonical P-256 points") {
  ServerKey server = serverKeyFromPrivate(scalarWithLast(2));
  const std::string ref = "12345678-1234-1234-1234-123456789abc";
  const std::string phoneKey =
      "BGsX0fLhLEJH+Lzm5WOkQPJ3A32BLeszoPShOUXYmMKWT+NC4v4af5uO5+tKfA+eFivOM1drMV7Oy7ZAaDe/UfU=";

  CHECK_FALSE(agree(server, "", ref).has_value());
  CHECK_FALSE(agree(server, "not base64", ref).has_value());
  CHECK_FALSE(agree(server, "!" + phoneKey.substr(1), ref).has_value());
  CHECK_FALSE(agree(server, phoneKey.substr(0, phoneKey.size() - 1), ref).has_value());
  CHECK_FALSE(agree(server, " " + phoneKey, ref).has_value());
  CHECK_FALSE(agree(server, phoneKey.substr(0, 20), ref).has_value());

  std::vector<uint8_t> wrongPrefix = base64ToBytes(phoneKey);
  wrongPrefix[0] = 5;
  CHECK_FALSE(agree(server, bytesToBase64(wrongPrefix), ref).has_value());

  std::vector<uint8_t> offCurve(65, 0);
  offCurve[0] = 4;
  CHECK_FALSE(agree(server, bytesToBase64(offCurve), ref).has_value());
}

TEST_CASE("push crypto random keys agree and default sealing uses a random nonce") {
  ServerKey first = newServerKey();
  ServerKey second = newServerKey();
  const std::string firstPublic = first.publicKeyBase64();
  const std::string secondPublic = second.publicKeyBase64();
  const std::vector<uint8_t> firstBytes = base64ToBytes(firstPublic);
  const std::vector<uint8_t> secondBytes = base64ToBytes(secondPublic);
  REQUIRE(firstBytes.size() == 65);
  REQUIRE(secondBytes.size() == 65);
  CHECK(firstBytes[0] == 4);
  CHECK(secondBytes[0] == 4);
  CHECK(firstPublic != secondPublic);

  const std::string session = "ses_random";
  const auto fromFirst = agree(first, secondPublic, session);
  const auto fromSecond = agree(second, firstPublic, session);
  REQUIRE(fromFirst.has_value());
  REQUIRE(fromSecond.has_value());
  CHECK(fromFirst->serverKey == firstPublic);
  CHECK(fromSecond->serverKey == secondPublic);
  CHECK(fromFirst->secret == fromSecond->secret);

  const std::string plaintext = "hello";
  const std::string boxOne = seal(fromFirst->secret, session, plaintext);
  const std::string boxTwo = seal(fromFirst->secret, session, plaintext);
  CHECK(boxOne != boxTwo);
  CHECK(base64ToBytes(boxOne).size() == 12 + plaintext.size() + 16);
  CHECK(openBox(fromFirst->secret, session, boxOne) == plaintext);
  CHECK(openBox(fromFirst->secret, session, boxTwo) == plaintext);

  const std::array<uint8_t, 12> nonce{};
  const std::string empty = seal(fromFirst->secret, session, "", nonce);
  CHECK(base64ToBytes(empty).size() == 28);
  CHECK(openBox(fromFirst->secret, session, empty).empty());
}

TEST_CASE("push crypto refuses invalid secret and private key inputs") {
  const std::array<uint8_t, 12> nonce{};
  CHECK_THROWS_AS(seal("AAAA", "id", "text", nonce), std::invalid_argument);
  CHECK_THROWS_AS(seal("!!!!", "id", "text", nonce), std::invalid_argument);
  CHECK_THROWS_AS(seal(std::string(44, 'A'), "id", "text", nonce), std::invalid_argument);

  const std::array<uint8_t, 32> zero{};
  CHECK_THROWS_AS(serverKeyFromPrivate(zero), std::invalid_argument);
  const std::array<uint8_t, 31> shortKey{};
  CHECK_THROWS_AS(serverKeyFromPrivate(shortKey), std::invalid_argument);
}
