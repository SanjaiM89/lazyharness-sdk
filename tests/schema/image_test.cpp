#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string>
#include <vector>

#include "schema/image.hpp"
#include "util/base64.hpp"

using namespace lazycode::schema::image;
namespace util = lazycode::util;

TEST_CASE("image host resizer normalizes bytes and enforces limits", "[image]") {
  int calls = 0;
  ResizerInput seen;
  Service service([&](const ResizerInput &input) -> std::optional<ResizerOutput> {
    ++calls;
    seen = input;
    return ResizerOutput{{0xff, 0xd8, 0xff}, "IMAGE/JPEG"};
  });

  const Content sample{"file:///photo.png", util::bytesToBase64(std::vector<std::uint8_t>{1, 2, 3}), "base64",
                       "image/png"};
  const auto normalized = service.normalize("photo.png", sample);
  REQUIRE(normalized.hasValue());
  CHECK(calls == 1);
  CHECK(seen.bytes == std::vector<std::uint8_t>{1, 2, 3});
  CHECK(seen.mime == "image/png");
  CHECK(seen.limits == Limits{});
  CHECK(normalized.value().uri == sample.uri);
  CHECK(normalized.value().content == util::bytesToBase64(std::vector<std::uint8_t>{0xff, 0xd8, 0xff}));
  CHECK(normalized.value().encoding == "base64");
  CHECK(normalized.value().mime == "image/jpeg");

  const auto invalid = service.normalize("bad.png", Content{"file:///bad.png", "%%%not-base64%%%", "base64", "image/png"});
  CHECK_FALSE(invalid.hasValue());
  CHECK(invalid.error().kind == ErrorKind::Decode);
  CHECK(invalid.error().message() == "Image could not be decoded: bad.png");

  const auto empty = service.normalize("empty.png", Content{"file:///empty.png", "", "base64", "image/png"});
  CHECK_FALSE(empty.hasValue());
  CHECK(empty.error().kind == ErrorKind::Decode);
}

TEST_CASE("image autoResize false skips the resizer and enforces base64 size", "[image]") {
  int calls = 0;
  Service service([&](const ResizerInput &) -> std::optional<ResizerOutput> {
    ++calls;
    return ResizerOutput{{0xff}, "image/png"};
  });
  service.transform([](Editor &editor) { editor.configure(LimitsUpdate{false, std::nullopt, std::nullopt, std::nullopt}); });

  const Content sample{"file:///photo.png", "AAAA", "base64", "image/png"};
  const auto unchanged = service.normalize("photo.png", sample);
  REQUIRE(unchanged.hasValue());
  CHECK(unchanged.value() == sample);
  CHECK(calls == 0);

  service.transform([](Editor &editor) {
    editor.configure(LimitsUpdate{std::nullopt, std::nullopt, std::nullopt, 3});
  });
  const auto error = service.normalize("photo.png", sample);
  CHECK_FALSE(error.hasValue());
  CHECK(error.error().kind == ErrorKind::Size);
  CHECK(error.error().width == 0);
  CHECK(error.error().height == 0);
  CHECK(error.error().bytes == 4);
  CHECK(error.error().maxBytes == 3);
  CHECK(error.error().message() ==
        "Image photo.png has base64 size 4, exceeding configured limit 3 bytes");
  CHECK(calls == 0);
}

TEST_CASE("image resizer failures warn once and fall back to size or unavailable errors", "[image]") {
  std::vector<std::pair<std::string, LogFields>> warnings;
  Service service(
      [](const ResizerInput &) -> std::optional<ResizerOutput> { throw std::runtime_error("service unavailable"); },
      [&](const std::string &event, const LogFields &fields) { warnings.emplace_back(event, fields); });

  const Content sample{"file:///photo.png", "AAAA", "base64", "image/png"};
  const auto unavailable = service.normalize("photo.png", sample);
  CHECK_FALSE(unavailable.hasValue());
  CHECK(unavailable.error().kind == ErrorKind::ResizerUnavailable);
  REQUIRE(warnings.size() == 1);
  CHECK(warnings[0].first == "image.resizer_failed");
  CHECK(warnings[0].second.at("resource") == "photo.png");
  CHECK(warnings[0].second.at("error") == "service unavailable");

  service.transform([](Editor &editor) {
    editor.configure(LimitsUpdate{std::nullopt, std::nullopt, std::nullopt, 3});
  });
  const auto sized = service.normalize("photo.png", sample);
  CHECK_FALSE(sized.hasValue());
  CHECK(sized.error().kind == ErrorKind::Size);
  CHECK(sized.error().bytes == 4);
  CHECK(warnings.size() == 2);
}

TEST_CASE("image resizer output validation and callback isolation", "[image]") {
  std::vector<std::pair<std::string, LogFields>> warnings;
  ResizerOutput output{{1, 2, 3}, "image/webp"};
  bool returnOutput = true;
  Service service(
      [&](const ResizerInput &input) -> std::optional<ResizerOutput> {
        const_cast<ResizerInput &>(input).limits.maxWidth = 1;
        if (!returnOutput) return std::nullopt;
        return output;
      },
      [&](const std::string &event, const LogFields &fields) { warnings.emplace_back(event, fields); });
  service.transform([&](Editor &editor) {
    editor.configure(LimitsUpdate{std::nullopt, 1200, 900, std::nullopt});
  });

  const Content sample{"file:///photo.png", "AAAA", "base64", "image/png"};
  const auto first = service.normalize("first.png", sample);
  REQUIRE(first.hasValue());
  CHECK(first.value().mime == "image/webp");
  const auto second = service.normalize("second.png", sample);
  REQUIRE(second.hasValue());
  CHECK(service.limits()->maxWidth == 1200);
  CHECK(service.limits()->maxHeight == 900);

  // Exact maxBase64Bytes accepts output; one byte below rejects with the encoded count.
  service.transform([&](Editor &editor) {
    editor.configure(LimitsUpdate{std::nullopt, std::nullopt, std::nullopt, 4});
  });
  const auto exact = service.normalize("photo.png", sample);
  REQUIRE(exact.hasValue());
  CHECK(exact.value().content == util::bytesToBase64(std::vector<std::uint8_t>{1, 2, 3}));
  service.transform([&](Editor &editor) {
    editor.configure(LimitsUpdate{std::nullopt, std::nullopt, std::nullopt, 3});
  });
  const auto tooSmall = service.normalize("photo.png", sample);
  CHECK_FALSE(tooSmall.hasValue());
  CHECK(tooSmall.error().kind == ErrorKind::Size);
  CHECK(tooSmall.error().bytes == 4);

  service.transform([&](Editor &editor) {
    editor.configure(LimitsUpdate{std::nullopt, std::nullopt, std::nullopt, 5 * 1024 * 1024});
  });
  returnOutput = false;
  const auto keep = service.normalize("photo.png", sample);
  REQUIRE(keep.hasValue());
  CHECK(keep.value() == sample);

  output = ResizerOutput{{}, "image/png"};
  returnOutput = true;
  const auto emptyOutput = service.normalize("photo.png", sample);
  CHECK_FALSE(emptyOutput.hasValue());
  CHECK(emptyOutput.error().kind == ErrorKind::ResizerUnavailable);
  REQUIRE(warnings.size() == 1);
  CHECK(warnings[0].first == "image.resizer_invalid_output");
  CHECK(warnings[0].second.at("resource") == "photo.png");
  CHECK(warnings[0].second.at("mime") == "image/png");
  CHECK(warnings[0].second.at("bytes") == "0");

  output = ResizerOutput{{9}, "image/bmp"};
  const auto badMime = service.normalize("photo.png", sample);
  CHECK_FALSE(badMime.hasValue());
  CHECK(badMime.error().kind == ErrorKind::ResizerUnavailable);
  CHECK(warnings.size() == 2);
  CHECK(warnings[1].second.at("mime") == "image/bmp");
}

TEST_CASE("image transform disposal restores default limits", "[image]") {
  Service service([](const ResizerInput &) -> std::optional<ResizerOutput> {
    return ResizerOutput{{1}, "image/png"};
  });
  auto registration = service.transform([](Editor &editor) {
    editor.configure(LimitsUpdate{std::nullopt, 800, 800, std::nullopt});
  });
  CHECK(service.limits()->maxWidth == 800);
  registration.dispose();
  CHECK(service.limits()->maxWidth == DEFAULT_MAX_WIDTH);
  CHECK(service.limits()->maxHeight == DEFAULT_MAX_HEIGHT);
}
