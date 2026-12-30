#include <catch2/catch_test_macros.hpp>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "schema/image.hpp"
#include "schema/image_photon.hpp"
#include "util/base64.hpp"

using namespace lazycode::schema::image_photon;
using lazycode::schema::image::Content;
using lazycode::schema::image::Limits;

namespace {

struct FakeImage : Photon::Image {
  int w = 0;
  int h = 0;
  std::vector<std::uint8_t> pixels;
  std::vector<std::uint8_t> png;
  std::map<int, std::vector<std::uint8_t>> jpeg;
  mutable int pngCalls = 0;
  mutable std::map<int, int> jpegCalls;

  FakeImage(int width, int height) : w(width), h(height), pixels(static_cast<std::size_t>(width) * height * 4, 255) {}

  int width() const override { return w; }
  int height() const override { return h; }
  std::vector<std::uint8_t> rawPixels() const override { return pixels; }
  std::vector<std::uint8_t> bytes() const override {
    ++pngCalls;
    return png;
  }
  std::vector<std::uint8_t> bytesJpeg(int quality) const override {
    ++jpegCalls[quality];
    const auto found = jpeg.find(quality);
    return found == jpeg.end() ? std::vector<std::uint8_t>{} : found->second;
  }
};

struct FakePhoton : Photon {
  std::shared_ptr<FakeImage> decoded;
  std::function<std::shared_ptr<FakeImage>(int, int)> resizer;
  bool throwDecode = false;
  std::vector<std::array<int, 3>> resizeCalls;
  std::vector<std::shared_ptr<FakeImage>> created;

  std::shared_ptr<Image> newFromByteslice(std::span<const std::uint8_t>) override {
    if (throwDecode) throw std::runtime_error("decode failure");
    return decoded;
  }

  std::shared_ptr<Image> resize(const Image &, int width, int height, SamplingFilter filter) override {
    resizeCalls.push_back({width, height, static_cast<int>(filter)});
    auto image = resizer ? resizer(width, height) : std::make_shared<FakeImage>(width, height);
    created.push_back(image);
    return image;
  }
};

std::vector<std::uint8_t> bytesOfSize(std::size_t size, std::uint8_t fill = 1) {
  return std::vector<std::uint8_t>(size, fill);
}

Content base64Content(std::size_t rawSize, const std::string &mime) {
  return Content{"file:///fixture.png", lazycode::util::bytesToBase64(bytesOfSize(rawSize)), "base64", mime};
}

}  // namespace

TEST_CASE("photon normalize decodes base64 and applies size passthrough rules", "[image-photon]") {
  FakePhoton photon;
  photon.decoded = std::make_shared<FakeImage>(100, 100);

  Limits limits;
  const Content small = base64Content(3, "image/png");
  const Result unchanged = normalize(photon, small, limits);
  CHECK(unchanged.tag == Result::Tag::Unchanged);

  const Result nonPng = normalize(photon, base64Content(3, "image/webp"), limits);
  CHECK(nonPng.tag == Result::Tag::Unchanged);

  const Result empty = normalize(photon, Content{"file:///e.png", "", "base64", "image/png"}, limits);
  CHECK(empty.tag == Result::Tag::DecodeError);
  const Result invalid = normalize(photon, Content{"file:///e.png", "%%%", "base64", "image/png"}, limits);
  CHECK(invalid.tag == Result::Tag::DecodeError);

  photon.throwDecode = true;
  const Result failedDecode = normalize(photon, small, limits);
  CHECK(failedDecode.tag == Result::Tag::DecodeError);
  photon.throwDecode = false;
  photon.decoded = nullptr;
  const Result nullDecode = normalize(photon, small, limits);
  CHECK(nullDecode.tag == Result::Tag::DecodeError);

  photon.decoded = std::make_shared<FakeImage>(4000, 2000);
  Limits disabled;
  disabled.autoResize = false;
  const Content big = base64Content(30, "image/png");
  const Result sized = normalize(photon, big, disabled);
  REQUIRE(sized.tag == Result::Tag::SizeError);
  REQUIRE(sized.size.has_value());
  CHECK(sized.size->width == 4000);
  CHECK(sized.size->height == 2000);
  CHECK(sized.size->bytes == static_cast<std::int64_t>(big.content.size()));
  CHECK(sized.size->maxWidth == 2000);
  CHECK(sized.size->maxHeight == 2000);
  CHECK(sized.size->maxBytes == 5 * 1024 * 1024);

  Limits disabledFitting;
  disabledFitting.autoResize = false;
  photon.decoded = std::make_shared<FakeImage>(100, 100);
  const Result unchangedDisabled = normalize(photon, small, disabledFitting);
  CHECK(unchangedDisabled.tag == Result::Tag::Unchanged);
}

TEST_CASE("photon normalize recompresses large opaque PNG but keeps transparent PNG", "[image-photon]") {
  Limits limits;
  limits.maxBase64Bytes = 1'000'000;

  FakePhoton photon;
  photon.decoded = std::make_shared<FakeImage>(600, 600);
  // 600x600 exceeds the small-PNG pixel bound and 400000 chars exceeds the byte bound.
  Content large = Content{"file:///large.png", std::string(400'000, 'A'), "base64", "image/png"};

  photon.decoded->jpeg[80] = bytesOfSize(75);
  const Result compressed = normalize(photon, large, limits);
  REQUIRE(compressed.tag == Result::Tag::Content);
  REQUIRE(compressed.content.has_value());
  CHECK(compressed.content->mime == "image/jpeg");
  CHECK(compressed.content->content == lazycode::util::bytesToBase64(bytesOfSize(75)));
  CHECK(compressed.content->uri == large.uri);
  CHECK(compressed.content->encoding == "base64");

  // If JPEG is not smaller than the original, the image stays unchanged.
  photon.decoded->jpeg[80] = bytesOfSize(500'000);
  const Result notSmaller = normalize(photon, large, limits);
  CHECK(notSmaller.tag == Result::Tag::Unchanged);

  // More than 5% transparent sampled pixels keep the original PNG.
  photon.decoded->pixels.assign(static_cast<std::size_t>(600) * 600 * 4, 0);
  photon.decoded->jpeg[80] = bytesOfSize(75);
  const Result transparent = normalize(photon, large, limits);
  CHECK(transparent.tag == Result::Tag::Unchanged);
}

TEST_CASE("photon normalize resizes progressively with PNG or JPEG encoder order", "[image-photon]") {
  Limits limits;
  limits.maxWidth = 300;
  limits.maxHeight = 300;
  limits.maxBase64Bytes = 100;

  // Non-transparent large image: JPEG-first ordering at 300x300. 80 fails, 70 fits.
  FakePhoton jpegFirst;
  jpegFirst.decoded = std::make_shared<FakeImage>(600, 600);
  jpegFirst.resizer = [](int width, int height) {
    auto image = std::make_shared<FakeImage>(width, height);
    image->png = bytesOfSize(100);
    image->jpeg[80] = bytesOfSize(100);
    image->jpeg[70] = bytesOfSize(75);
    return image;
  };
  const Result jpegResult = normalize(jpegFirst, base64Content(3, "image/png"), limits);
  REQUIRE(jpegResult.tag == Result::Tag::Content);
  REQUIRE(jpegResult.content.has_value());
  CHECK(jpegResult.content->mime == "image/jpeg");
  CHECK(jpegResult.content->content == lazycode::util::bytesToBase64(bytesOfSize(75)));
  REQUIRE(jpegFirst.resizeCalls.size() == 1);
  CHECK(jpegFirst.resizeCalls[0] == std::array<int, 3>{300, 300, 0});
  REQUIRE(jpegFirst.created.size() == 1);
  CHECK(jpegFirst.created[0]->jpegCalls.at(80) == 1);
  CHECK(jpegFirst.created[0]->jpegCalls.at(70) == 1);
  CHECK_FALSE(jpegFirst.created[0]->jpegCalls.contains(55));
  CHECK(jpegFirst.created[0]->pngCalls == 0);

  // Transparent large image: PNG-first at 300x300.
  FakePhoton transparent;
  transparent.decoded = std::make_shared<FakeImage>(600, 600);
  transparent.decoded->pixels.assign(static_cast<std::size_t>(600) * 600 * 4, 0);
  transparent.resizer = [](int width, int height) {
    auto image = std::make_shared<FakeImage>(width, height);
    image->png = bytesOfSize(75);
    image->jpeg[80] = bytesOfSize(75);
    return image;
  };
  const Result pngResult = normalize(transparent, base64Content(3, "image/png"), limits);
  REQUIRE(pngResult.tag == Result::Tag::Content);
  CHECK(pngResult.content->mime == "image/png");
  REQUIRE(transparent.created.size() == 1);
  CHECK(transparent.created[0]->pngCalls == 1);
  CHECK(transparent.created[0]->jpegCalls.empty());

  // 300x300 outputs all fail; 225x225 is small enough for PNG-first and PNG fits.
  FakePhoton progressive;
  progressive.decoded = std::make_shared<FakeImage>(600, 600);
  progressive.resizer = [](int width, int height) {
    auto image = std::make_shared<FakeImage>(width, height);
    const std::size_t size = width > 225 ? 100 : 75;
    image->png = bytesOfSize(size);
    for (const int quality : {80, 70, 55, 40}) image->jpeg[quality] = bytesOfSize(size);
    return image;
  };
  const Result progressiveResult = normalize(progressive, base64Content(3, "image/png"), limits);
  REQUIRE(progressiveResult.tag == Result::Tag::Content);
  CHECK(progressiveResult.content->mime == "image/png");
  REQUIRE(progressive.resizeCalls.size() == 2);
  CHECK(progressive.resizeCalls[0] == std::array<int, 3>{300, 300, 0});
  CHECK(progressive.resizeCalls[1] == std::array<int, 3>{225, 225, 0});
  CHECK(progressive.created[0]->jpegCalls.at(80) == 1);
  CHECK(progressive.created[0]->jpegCalls.at(40) == 1);
  CHECK(progressive.created[0]->pngCalls == 1);
  CHECK(progressive.created[1]->pngCalls == 1);
  CHECK(progressive.created[1]->jpegCalls.empty());

  // Everything exceeds maxBase64Bytes: report the original size error.
  FakePhoton none;
  none.decoded = std::make_shared<FakeImage>(600, 600);
  none.resizer = [](int width, int height) {
    auto image = std::make_shared<FakeImage>(width, height);
    image->png = bytesOfSize(100);
    for (const int quality : {80, 70, 55, 40}) image->jpeg[quality] = bytesOfSize(100);
    return image;
  };
  const Content original = base64Content(3, "image/png");
  const Result failed = normalize(none, original, limits);
  REQUIRE(failed.tag == Result::Tag::SizeError);
  REQUIRE(failed.size.has_value());
  CHECK(failed.size->width == 600);
  CHECK(failed.size->height == 600);
  CHECK(failed.size->bytes == static_cast<std::int64_t>(original.content.size()));
}

TEST_CASE("photon wasm providers resolve platform paths and availability", "[image-photon]") {
  std::vector<std::string> resolved;
  const auto resolver = [&](const std::string &name) {
    resolved.push_back(name);
    return std::string("/pkg/node_modules/photon_rs_bg.wasm");
  };

  CHECK(nodeWasmPath(std::string("/custom/photon.wasm"), resolver) == "/custom/photon.wasm");
  CHECK(nodeWasmPath(std::string(""), resolver) == "");
  CHECK(resolved.empty());
  CHECK(nodeWasmPath(std::nullopt, resolver) == "/pkg/node_modules/photon_rs_bg.wasm");
  REQUIRE(resolved.size() == 1);
  CHECK(resolved[0] == "@silvia-odwyer/photon-node/photon_rs_bg.wasm");

  CHECK(bunWasmPath("/bundle/photon_rs_bg.wasm") == "/bundle/photon_rs_bg.wasm");
  CHECK(workerdWasmPath() == "");
  CHECK(available("/bundle/photon_rs_bg.wasm"));
  CHECK_FALSE(available(workerdWasmPath()));

  ensureAvailable("/bundle/photon_rs_bg.wasm");
  try {
    ensureAvailable(workerdWasmPath());
    FAIL("expected unavailable photon wasm to throw");
  } catch (const std::runtime_error &error) {
    CHECK(std::string(error.what()) == "photon wasm is unavailable");
  }
}
