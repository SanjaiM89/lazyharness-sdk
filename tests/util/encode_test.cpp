#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string>

#include "util/encode.hpp"

TEST_CASE("uses unpadded URL-safe UTF-8 base64", "[encode]") {
  using lazycode::util::base64Decode;
  using lazycode::util::base64Encode;
  REQUIRE(base64Encode("hello") == "aGVsbG8");
  REQUIRE(base64Encode("\xE2\x9C\x93 \xC3\xA0 la mode") == "4pyTIMOgIGxhIG1vZGU");
  REQUIRE(base64Decode("4pyTIMOgIGxhIG1vZGU") == "\xE2\x9C\x93 \xC3\xA0 la mode");
  REQUIRE(base64Decode("dXNlcjpwYXNz") == "user:pass");
}

TEST_CASE("rejects invalid base64", "[encode]") {
  REQUIRE_THROWS_AS(lazycode::util::base64Decode("%%%"), std::invalid_argument);
}

TEST_CASE("keeps stable FNV checksums", "[encode]") {
  using lazycode::util::checksum;
  REQUIRE_FALSE(checksum("").has_value());
  REQUIRE(checksum("hello") == std::optional<std::string>("m3bicr"));
  REQUIRE(checksum("\xE2\x9C\x93 \xC3\xA0 la mode") == std::optional<std::string>("jmczk0"));
}

TEST_CASE("samples large values without changing the size boundary", "[encode]") {
  using lazycode::util::checksum;
  using lazycode::util::sampledChecksum;
  std::string value;
  for (int index = 0; index < 100; index++) value += "abcdef";
  REQUIRE(sampledChecksum(value, value.size()) == checksum(value));
  REQUIRE(sampledChecksum(value, value.size() - 1) == "600:1isj1k5:1isj1k5:1isj1k5:1isj1k5:1isj1k5");
}

TEST_CASE("hashes the end of large values", "[encode]") {
  using lazycode::util::sampledChecksum;
  const std::string value(500001, 'a');
  const std::string modified = value.substr(0, value.size() - 1) + "b";
  REQUIRE(sampledChecksum(modified) != sampledChecksum(value));
}
