#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "util/mime.hpp"

namespace {

using lazycode::util::mime::detect;
using lazycode::util::mime::detectMedia;

std::vector<uint8_t> fromBytes(std::initializer_list<int> values) {
  std::vector<uint8_t> out;
  out.reserve(values.size());
  for (const int value : values) out.push_back(static_cast<uint8_t>(value));
  return out;
}

std::vector<uint8_t> fromString(const std::string &text) {
  return std::vector<uint8_t>(text.begin(), text.end());
}

std::vector<uint8_t> fromHex(const std::string &hex) {
  std::vector<uint8_t> out;
  out.reserve(hex.size() / 2);
  for (size_t index = 0; index + 1 < hex.size(); index += 2) {
    out.push_back(static_cast<uint8_t>(std::stoi(hex.substr(index, 2), nullptr, 16)));
  }
  return out;
}

void requireNoMedia(const std::vector<uint8_t> &bytes, const std::string &mime) {
  REQUIRE_FALSE(detectMedia(bytes).has_value());
  REQUIRE(detect(bytes) == mime);
}

}  // namespace

TEST_CASE("leaves sample 65 without media headers to the text fallback", "[mime]") {
  requireNoMedia(fromBytes({65}), "text/plain");
}

TEST_CASE("leaves sample 255 without media headers to the text fallback", "[mime]") {
  requireNoMedia(fromBytes({0xff}), "application/octet-stream");
}

TEST_CASE("leaves sample 226,130 without media headers to the text fallback", "[mime]") {
  // A sample may end inside a UTF-8 character.
  requireNoMedia(fromBytes({0xe2, 0x82}), "text/plain");
}

TEST_CASE("leaves sample 255,254,97,0 without media headers to the text fallback", "[mime]") {
  // A UTF-16LE byte order mark is not MPEG audio.
  requireNoMedia(fromBytes({0xff, 0xfe, 0x61, 0x00}), "application/octet-stream");
}

TEST_CASE("keeps ordinary text starting with BM as text", "[mime]") {
  for (const std::string &text : {std::string("BM"), std::string("BMW service schedule\n")}) {
    REQUIRE(detect(fromString(text)) == "text/plain");
  }
}

TEST_CASE("detects Windows and OS/2 bitmaps from a prefix", "[mime]") {
  // 1x1, 24-bit bitmaps with a four-byte padded pixel row.
  const std::string windows = "424d3a000000000000003600000028000000010000000100000001001800" +
                              std::string(28 * 2, '0');
  const std::string os2 = "424d1e000000000000001a0000000c000000010001000100180000000000";
  for (const std::string &hex : {windows, os2}) {
    const auto bytes = fromHex(hex);
    REQUIRE(detect(bytes) == "image/bmp");
    const std::vector<uint8_t> prefix(bytes.begin(), bytes.begin() + 18);
    REQUIRE(detect(prefix) == "image/bmp");
  }
}

TEST_CASE("finds a PDF header within the first kilobyte", "[mime]") {
  auto pdf = [](const std::string &prefix) {
    std::vector<uint8_t> bytes = fromString(prefix);
    const std::vector<uint8_t> header = fromString("%PDF-1.7\n%");
    bytes.insert(bytes.end(), header.begin(), header.end());
    const std::vector<uint8_t> binary = fromBytes({0xe2, 0xe3, 0xcf, 0xd3});
    bytes.insert(bytes.end(), binary.begin(), binary.end());
    bytes.push_back('\n');
    return bytes;
  };
  REQUIRE(detect(pdf("")) == "application/pdf");
  REQUIRE(detect(pdf("\r\n")) == "application/pdf");
  REQUIRE(detect(pdf(std::string(1000, 'x'))) == "application/pdf");
  REQUIRE(detect(pdf(std::string(2000, 'x'))) == "application/octet-stream");
  REQUIRE(detect(pdf("\xEF\xBB\xBF")) == "application/pdf");
}

TEST_CASE("leaves containers with a PDF member to the binary fallback", "[mime]") {
  std::vector<uint8_t> pdf = fromString("%PDF-1.7\n%");
  const std::vector<uint8_t> binary = fromBytes({0xe2, 0xe3, 0xcf, 0xd3});
  pdf.insert(pdf.end(), binary.begin(), binary.end());
  pdf.push_back('\n');

  std::vector<uint8_t> tar(512, 0);
  auto writeAt = [&tar](size_t offset, const std::string &text) {
    for (size_t index = 0; index < text.size(); ++index) tar[offset + index] = static_cast<uint8_t>(text[index]);
  };
  writeAt(0, "doc.pdf");
  writeAt(100, std::string("0000644\0", 8));
  writeAt(257, std::string("ustar\0", 6));

  std::vector<uint8_t> zip = fromHex("504b03040a0000000000" + std::string(16 * 2, '0') + "07000000");
  const auto name = fromString("doc.pdf");
  zip.insert(zip.end(), name.begin(), name.end());

  for (auto bytes : {tar, zip}) {
    const auto combined = [&] {
      auto out = bytes;
      out.insert(out.end(), pdf.begin(), pdf.end());
      return out;
    }();
    REQUIRE(detect(combined) == "application/octet-stream");
  }
}

TEST_CASE("keeps text mentioning a PDF header as text", "[mime]") {
  for (const std::string &text : {std::string("Every PDF starts with %PDF-1.7 on its first line.\n"),
                                  std::string("header:\n%PDF-2.0\n")}) {
    REQUIRE(detect(fromString(text)) == "text/plain");
  }
  for (const std::string &text : {std::string("Caf\xE9 notes: %PDF-1.4 header\n"),
                                  std::string("Notes: %PDF-1.4 header, caf\xE9\n"),
                                  std::string("header:\n%PDF-1.4\nr\xE9sum\xE9\n")}) {
    REQUIRE_FALSE(detectMedia(fromString(text)).has_value());
  }
}

TEST_CASE("detects audio and video container ID3v2 as audio/mpeg", "[mime]") {
  REQUIRE(detect(fromHex("49443304000000000000")) == "audio/mpeg");
}

TEST_CASE("detects audio and video container MPEG frame as audio/mpeg", "[mime]") {
  REQUIRE(detect(fromHex("fffbb064")) == "audio/mpeg");
}

TEST_CASE("detects audio and video container RIFF WAVE as audio/wav", "[mime]") {
  REQUIRE(detect(fromHex("524946460000000057415645666d7420")) == "audio/wav");
}

TEST_CASE("detects audio and video container EBML WebM as video/webm", "[mime]") {
  REQUIRE(detect(fromHex("1a45dfa39f428681014282847765626d")) == "video/webm");
}

TEST_CASE("detects audio and video container EBML Matroska as video/x-matroska", "[mime]") {
  REQUIRE(detect(fromHex("1a45dfa3a3428681014282886d6174726f736b61")) == "video/x-matroska");
}

TEST_CASE("detects audio and video container Ogg as audio/ogg", "[mime]") {
  REQUIRE(detect(fromHex("4f6767530002")) == "audio/ogg");
}

TEST_CASE("detects audio and video container FLAC as audio/flac", "[mime]") {
  REQUIRE(detect(fromHex("664c614300000022")) == "audio/flac");
}

TEST_CASE("detects audio and video container AAC as audio/aac", "[mime]") {
  REQUIRE(detect(fromHex("fff15080")) == "audio/aac");
}

TEST_CASE("detects audio and video container AIFF as audio/aiff", "[mime]") {
  REQUIRE(detect(fromHex("464f524d0000000041494646434f4d4d")) == "audio/aiff");
}

TEST_CASE("tells ISO-BMFF brands apart", "[mime]") {
  REQUIRE(detect(fromHex("000000206674797061766966000000004d695072617669666d6961666d696631")) == "image/avif");
  REQUIRE(detect(fromHex("000000186674797061766973000000006d73663161766973")) == "image/avif");
  REQUIRE(detect(fromHex("00000018667479706d69663100000000617669666d69663100000000")) == "image/avif");
  REQUIRE(detect(fromHex("000000246674797068656963000000006d6966314d6950726d6961664d694842")) == "image/heic");
  REQUIRE(detect(fromHex("00000018667479706d69663100000000686569636d69663100000000")) == "image/heic");
  REQUIRE(detect(fromHex("000000206674797069736f6d0000020069736f6d69736f32617663316d703431")) == "video/mp4");
  REQUIRE(detect(fromHex("00000014667479707174202000000200717420200000000877696465")) == "video/quicktime");
  REQUIRE(detect(fromHex("0000001c667479704d344120000002004d34412069736f6d69736f3200000008")) == "audio/mp4");
}
