#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "ai/protocols/utils/image_sizing.hpp"

using namespace lazycode::ai::protocols::utils::image_sizing;

namespace {

const Limits GPT_IMAGE_2{16, std::nullopt, 3840, 655360, 8294400, 3};
const std::vector<Size> STANDARD = {{1024, 1024}, {1536, 1024}, {1024, 1536}};

}  // namespace

TEST_CASE("fits an aspect ratio at a resolution tier", "[ai-image-sizing]") {
  REQUIRE(fit({}, Limits{16}) == Size{1024, 1024});
  REQUIRE(fit({.aspect = "16:9"}, GPT_IMAGE_2) == Size{1360, 768});
  REQUIRE(fit({.aspect = "9:16", .resolution = "2K"}, GPT_IMAGE_2) == Size{1536, 2736});
  REQUIRE(fit({.aspect = "1:1", .resolution = "0.5K"}, Limits{16}) == Size{512, 512});
}

TEST_CASE("stays within the provider's limits", "[ai-image-sizing]") {
  REQUIRE(fit({.aspect = "16:9", .resolution = "4K"}, GPT_IMAGE_2) == Size{3840, 2160});
  REQUIRE(fit({.aspect = "1:1", .resolution = "4K"}, GPT_IMAGE_2) == Size{2880, 2880});
  REQUIRE(fit({.aspect = "1:1", .resolution = "0.5K"}, GPT_IMAGE_2) == Size{816, 816});
  REQUIRE(fit({.aspect = "4:1"}, GPT_IMAGE_2) == Size{1776, 592});
  REQUIRE(fit({.aspect = "16:9", .resolution = "2K"}, Limits{16, std::nullopt, std::nullopt, std::nullopt, 2048.0 * 2048}) ==
          Size{2720, 1536});
  REQUIRE(fit({.aspect = "16:9"}, Limits{32, 1024, 2048}) == Size{1824, 1024});
}

TEST_CASE("picks the nearest listed size by aspect, then by pixel count", "[ai-image-sizing]") {
  REQUIRE(nearest({.aspect = "16:9"}, STANDARD) == Size{1536, 1024});
  REQUIRE(nearest({.aspect = "3:4"}, STANDARD) == Size{1024, 1536});
  REQUIRE(nearest({.resolution = "0.5K"}, {{256, 256}, {512, 512}, {1024, 1024}}) == Size{512, 512});
}
