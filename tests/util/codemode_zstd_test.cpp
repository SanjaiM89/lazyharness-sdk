#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <zstd.h>

#include <stdexcept>
#include <string>

#include "util/codemode_zstd.hpp"

using lazycode::util::codemode_zstd::compress;
using lazycode::util::codemode_zstd::decompress;

TEST_CASE("CodeMode zstd compress and decompress round-trip standard frames", "[codemode-zstd]") {
  const std::string binary("line\0value\xff\x01", 12);
  for (const std::string &input : {std::string(), std::string("hello"), binary}) {
    const std::string frame = compress(input, 1);
    CHECK(frame != input);
    CHECK(ZSTD_getFrameContentSize(frame.data(), frame.size()) == input.size());
    CHECK(decompress(frame) == input);

    // Frame is readable by libzstd directly and output is deterministic.
    CHECK(compress(input, 1) == frame);
    const unsigned long long size = ZSTD_getFrameContentSize(frame.data(), frame.size());
    std::string direct(static_cast<std::size_t>(size), '\0');
    const std::size_t written = ZSTD_decompress(direct.data(), direct.size(), frame.data(), frame.size());
    REQUIRE(!ZSTD_isError(written));
    CHECK(direct == input);
  }

  // Larger data and a different level still round-trip.
  std::string large;
  for (int i = 0; i < 20000; ++i) large += "snapshot line " + std::to_string(i % 97) + "\n";
  const std::string level3 = compress(large, 3);
  CHECK(decompress(level3) == large);
  const std::string level0 = compress(large, 0);
  CHECK(decompress(level0) == large);
}

TEST_CASE("CodeMode zstd decompress accepts frames without pledged content size", "[codemode-zstd]") {
  std::string payload;
  for (int i = 0; i < 5000; ++i) payload += "streamed payload " + std::to_string(i) + "\n";

  ZSTD_CCtx *context = ZSTD_createCCtx();
  REQUIRE(context != nullptr);
  REQUIRE(!ZSTD_isError(ZSTD_CCtx_setParameter(context, ZSTD_c_contentSizeFlag, 0)));
  REQUIRE(!ZSTD_isError(ZSTD_CCtx_setParameter(context, ZSTD_c_compressionLevel, 1)));
  const std::size_t bound = ZSTD_compressBound(payload.size());
  std::string frame(bound, '\0');
  const std::size_t size = ZSTD_compress2(context, frame.data(), frame.size(), payload.data(), payload.size());
  ZSTD_freeCCtx(context);
  REQUIRE(!ZSTD_isError(size));
  frame.resize(size);

  REQUIRE(ZSTD_getFrameContentSize(frame.data(), frame.size()) == ZSTD_CONTENTSIZE_UNKNOWN);
  CHECK(decompress(frame) == payload);
}

TEST_CASE("CodeMode zstd rejects invalid levels and corrupt frames", "[codemode-zstd]") {
  REQUIRE_THROWS_AS(compress("data", 100000), std::invalid_argument);
  REQUIRE_THROWS_AS(compress("data", -1000000), std::invalid_argument);

  REQUIRE_THROWS_WITH(decompress("not zstd"), "zstd decompress: not a zstd frame");

  const std::string frame = compress("some data that should fail when truncated", 1);
  REQUIRE_THROWS_AS(decompress(frame.substr(0, frame.size() / 2)), std::runtime_error);

  // A lying pledged content size is caught by ZSTD_decompress.
  std::string corrupt = frame;
  corrupt[5] ^= 0x7f;
  REQUIRE_THROWS_AS(decompress(corrupt), std::runtime_error);
}
