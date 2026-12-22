#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

#include "util/base64.hpp"

TEST_CASE("encodes as standard base64 and decodes back to the same bytes", "[base64]") {
  std::vector<uint8_t> bytes(70000);
  for (size_t index = 0; index < bytes.size(); index++) bytes[index] = static_cast<uint8_t>(index % 256);
  const std::string encoded = lazycode::util::bytesToBase64(bytes);
  REQUIRE(lazycode::util::base64ToBytes(encoded) == bytes);
}
