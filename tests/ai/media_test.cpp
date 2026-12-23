#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/utils/media_type.hpp"
#include "util/base64.hpp"

using namespace lazycode::ai::media;
using lazycode::ai::utils::media_type::detectMediaType;
using lazycode::schema::decode;
using lazycode::schema::encode;
using lazycode::schema::Json;

namespace {

std::vector<uint8_t> fromText(const std::string &text) { return std::vector<uint8_t>(text.begin(), text.end()); }

std::vector<uint8_t> fromHex(const std::string &hex) {
  std::vector<uint8_t> out;
  for (size_t index = 0; index + 1 < hex.size(); index += 2) out.push_back(static_cast<uint8_t>(std::stoi(hex.substr(index, 2), nullptr, 16)));
  return out;
}

const std::vector<uint8_t> PNG = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0, 0, 0, 0};
const std::vector<uint8_t> JPEG = {0xff, 0xd8, 0xff, 0xe0, 0, 0};
const std::vector<uint8_t> GIF = {0x47, 0x49, 0x46, 0x38, 0x39, 0x61};
const std::vector<uint8_t> WEBP = {0x52, 0x49, 0x46, 0x46, 0, 0, 0, 0, 0x57, 0x45, 0x42, 0x50};
const std::vector<uint8_t> PDF = {0x25, 0x50, 0x44, 0x46, 0x2d, 0x31};

const std::string PNG_BASE64 = lazycode::util::bytesToBase64(PNG);

}  // namespace

// ---------------------------------------------------------------------------
// media.test.ts
// ---------------------------------------------------------------------------

TEST_CASE("round-trips every source through Media.from(asset.source)", "[ai-media]") {
  const std::vector<Asset> assets = {
      bytes(PNG),
      base64("AQID", "image/png"),
      url("https://example.test/a.png", "image/png", 123, AssetOptions{std::nullopt, std::nullopt,
                                                                       std::map<std::string, std::string>{{"a", "b"}}}),
      ref("openai", "file_123", "image/webp"),
  };
  for (const Asset &asset : assets) {
    const Asset copy = from(asset.source);
    REQUIRE(copy.source == asset.source);
    REQUIRE(copy.mediaType == asset.mediaType);
    REQUIRE(copy.kind() == asset.kind());
    REQUIRE(copy.expiresAt() == asset.expiresAt());
  }
  std::vector<Kind> kinds;
  for (const Asset &asset : assets) kinds.push_back(asset.kind());
  REQUIRE(kinds == std::vector<Kind>{Kind::image, Kind::image, Kind::image, Kind::image});
  REQUIRE(url("https://example.test/unknown").mediaType == "application/octet-stream");
  REQUIRE(url("https://example.test/unknown").kind() == Kind::other);
  REQUIRE(base64("AQID", "application/pdf").kind() == Kind::document);
  REQUIRE(base64("AQID", "video/mp4").kind() == Kind::video);
  REQUIRE(base64("AQID", "audio/wav").kind() == Kind::audio);
}

TEST_CASE("parses data URLs and rejects malformed ones", "[ai-media]") {
  const Asset asset = fromDataUrl("data:image/jpeg;base64,/9j/").value();
  REQUIRE(asset.source == Source{Base64Source{"/9j/", "image/jpeg"}});
  REQUIRE(asset.mediaType == "image/jpeg");
  REQUIRE(fromDataUrl("data:text/plain;charset=utf-8;base64,aGk=").value().source ==
          Source{Base64Source{"aGk=", "text/plain"}});

  const auto invalidUrl = fromDataUrl("https://example.test/a.png");
  REQUIRE(!invalidUrl);
  REQUIRE(invalidUrl.error().message().find("Media data URLs must contain a MIME type and base64 data") !=
          std::string::npos);
  REQUIRE(!fromDataUrl("data:image/png,rawtext"));
}

TEST_CASE("detects media types from magic bytes", "[ai-media]") {
  REQUIRE(detectMediaType(PNG) == "image/png");
  REQUIRE(detectMediaType(JPEG) == "image/jpeg");
  REQUIRE(detectMediaType(GIF) == "image/gif");
  REQUIRE(detectMediaType(WEBP) == "image/webp");
  REQUIRE(detectMediaType(PDF) == "application/pdf");
  REQUIRE(!detectMediaType(std::vector<uint8_t>{1, 2, 3}));
  REQUIRE(detectMediaType(fromText("ID3\x04")) == "audio/mpeg");
  REQUIRE(detectMediaType(std::vector<uint8_t>{0xff, 0xfb, 0x90, 0x64}) == "audio/mpeg");
  REQUIRE(detectMediaType(std::vector<uint8_t>{0xff, 0xf3, 0x90, 0x64}) == "audio/mpeg");
  REQUIRE(detectMediaType(std::vector<uint8_t>{0xff, 0xf1, 0x50, 0x80}) == "audio/aac");
  REQUIRE(detectMediaType(fromText(std::string("RIFF\0\0\0\0WAVEfmt ", 16))) == "audio/wav");
  REQUIRE(detectMediaType(fromText(std::string("OggS\0\x02", 6))) == "audio/ogg");
  REQUIRE(detectMediaType(fromText(std::string("fLaC\0\0\0\x22", 8))) == "audio/flac");
  REQUIRE(detectMediaType(fromText(std::string("FORM\0\0\0\0AIFFCOMM", 16))) == "audio/aiff");
  REQUIRE(detectMediaType(fromText(std::string("RIFF\0\0\0\0AVI LIST", 16))) == "video/x-msvideo");
  REQUIRE(detectMediaType(fromHex("1a45dfa39f4286810142f7810142f2810442f381084282847765626d")) == "video/webm");
  REQUIRE(detectMediaType(fromHex("1a45dfa3a34286810142f7810142f2810442f381084282886d6174726f736b61")) ==
          "video/x-matroska");
  std::string theora("OggS\0\x02", 6);
  theora += std::string(20, '\0');
  theora += std::string("\x01\x2a\x80theora", 9);
  REQUIRE(detectMediaType(fromText(theora)) == "video/ogg");
  REQUIRE(!detectMediaType(std::vector<uint8_t>{0xff, 0xfe, 0x61, 0x00}));
  REQUIRE(bytes(PNG).mediaType == "image/png");
  REQUIRE(bytes({1, 2, 3}).mediaType == "application/octet-stream");
  REQUIRE(bytes({1, 2, 3}, "image/x-custom").mediaType == "image/x-custom");
}

TEST_CASE("tells ISO-BMFF brands apart", "[ai-media]") {
  REQUIRE(detectMediaType(fromHex("000000206674797061766966000000004d695072617669666d6961666d696631")) ==
          "image/avif");
  REQUIRE(detectMediaType(fromHex("000000186674797061766973000000006d73663161766973")) == "image/avif");
  REQUIRE(detectMediaType(fromHex("000000246674797068656963000000006d6966314d6950726d6961664d694842")) ==
          "image/heic");
  REQUIRE(detectMediaType(fromHex("00000018667479706d69663100000000617669666d69663100000000")) == "image/avif");
  REQUIRE(detectMediaType(fromHex("00000018667479706d69663100000000686569636d69663100000000")) == "image/heic");
  REQUIRE(detectMediaType(fromHex("000000206674797069736f6d0000020069736f6d69736f32617663316d703431")) ==
          "video/mp4");
  REQUIRE(detectMediaType(fromHex("00000014667479707174202000000200717420200000000877696465")) ==
          "video/quicktime");
  REQUIRE(detectMediaType(fromHex("0000001c667479704d344120000002004d34412069736f6d69736f3200000008")) ==
          "audio/mp4");
  REQUIRE(bytes(fromHex("000000206674797061766966000000004d695072617669666d6961666d696631")).kind() ==
          Kind::image);
}

TEST_CASE("keeps transient url download headers out of toJSON and AssetSchema encoding", "[ai-media]") {
  const Asset asset = url("https://cdn.example.test/video.mp4", "video/mp4", 42,
                          AssetOptions{std::nullopt, std::nullopt,
                                       std::map<std::string, std::string>{{"x-goog-api-key", "secret"}}});
  const UrlSource source{"https://cdn.example.test/video.mp4", "video/mp4", 42};

  const Json encodedAsset = asset.toJSON();
  REQUIRE(!encodedAsset.contains("headers"));
  REQUIRE(encodedAsset.dump().find("secret") == std::string::npos);
  REQUIRE(decode<Source>(encodedAsset.at("source")).value() == Source{source});

  const Json encoded = encode<Asset>(asset);
  REQUIRE(!encoded.contains("headers"));
  REQUIRE(decode<Source>(encoded.at("source")).value() == Source{source});

  const Json json = Json::parse(encode<Asset>(asset).dump());
  REQUIRE(json.dump().find("secret") == std::string::npos);
  const Asset restored = decode<Asset>(json).value();
  REQUIRE(restored.source == Source{source});
  REQUIRE(restored.expiresAt() == 42);
  REQUIRE(!restored.state().headers.has_value());
}

TEST_CASE("serializes bytes sources as base64 and caches inline payloads", "[ai-media]") {
  const Asset raw = bytes({1, 2, 3}, "image/png");
  const Json encoded = raw.toJSON();
  REQUIRE(encoded.at("source").at("data") == "AQID");

  const auto inlineRaw = raw.inline_();
  REQUIRE(inlineRaw);
  REQUIRE(inlineRaw->mediaType == "image/png");
  REQUIRE(inlineRaw->base64 == "AQID");
  REQUIRE(inlineRaw->dataUrl == "data:image/png;base64,AQID");
  REQUIRE(raw.state().base64 == "AQID");
  REQUIRE(raw.inline_() == inlineRaw);

  const Asset declared = base64("AQID", "IMAGE/PNG");
  REQUIRE(declared.inline_()->mediaType == "image/png");
  REQUIRE(!url("https://example.test/a.png").inline_());
  REQUIRE(!ref("openai", "file_1").inline_());
}

// ---------------------------------------------------------------------------
// media-input.test.ts (Media.make cases)
// ---------------------------------------------------------------------------

TEST_CASE("passes assets through", "[ai-media]") {
  const Asset asset = url("https://example.test/a.png");
  const auto made = make(Input{asset});
  REQUIRE(made);
  REQUIRE(made->source == asset.source);
}

TEST_CASE("sniffs bytes and array buffers", "[ai-media]") {
  REQUIRE(make(Input{PNG})->source == Source{BytesSource{PNG, "image/png"}});
  REQUIRE(make(Input{std::vector<uint8_t>{1, 2, 3}}, "application/x-thing")->mediaType ==
          "application/x-thing");
}

TEST_CASE("reads the media type from data URLs", "[ai-media]") {
  REQUIRE(make(Input{"data:image/png;base64," + PNG_BASE64})->source ==
          Source{Base64Source{PNG_BASE64, "image/png"}});
}

TEST_CASE("keeps http(s) and other URLs as url sources", "[ai-media]") {
  REQUIRE(make(Input{"https://example.test/a.png"}, "image/png")->source ==
          Source{UrlSource{"https://example.test/a.png", "image/png", std::nullopt}});
}

TEST_CASE("treats other strings as base64", "[ai-media]") {
  REQUIRE(make(Input{PNG_BASE64})->source == Source{Base64Source{PNG_BASE64, "image/png"}});
  REQUIRE(make(Input{"AQID"}, "application/pdf")->mediaType == "application/pdf");
}

TEST_CASE("requires a mediaType when the type cannot be detected", "[ai-media]") {
  REQUIRE(!make(Input{std::vector<uint8_t>{1, 2, 3}}));
  REQUIRE(!make(Input{"AQID"}));
  REQUIRE(!make(Input{"data:text/plain,hello"}));
}

TEST_CASE("rejects strings that are not base64", "[ai-media]") {
  const auto made = make(Input{"./photo.png"}, "image/png");
  REQUIRE(!made);
  REQUIRE(made.error().message().find("ai.file") != std::string::npos);
}

TEST_CASE("matches the data URL scheme in any case", "[ai-media]") {
  REQUIRE(make(Input{"DATA:image/png;base64," + PNG_BASE64})->mediaType == "image/png");
}

// ---------------------------------------------------------------------------
// utils/media-type.ts
// ---------------------------------------------------------------------------

TEST_CASE("file media types fall back to the path extension", "[ai-media]") {
  using lazycode::ai::utils::media_type::fileMediaType;
  using lazycode::ai::utils::media_type::mediaTypeExtension;

  REQUIRE(fileMediaType(PNG, "anything") == "image/png");
  REQUIRE(fileMediaType({1, 2, 3}, "notes.md") == "text/markdown");
  REQUIRE(fileMediaType({1, 2, 3}, "photo.HEIC") == "image/heic");
  // A path without a dot is its own extension, like upstream's slice.
  REQUIRE(fileMediaType({1, 2, 3}, "md") == "text/markdown");
  REQUIRE(!fileMediaType({1, 2, 3}, "unknown.bin"));

  // Reverse lookup keeps upstream's insertion order: jpg before jpeg.
  REQUIRE(mediaTypeExtension("image/jpeg") == "jpg");
  REQUIRE(mediaTypeExtension("audio/mp3") == "mp3");
  REQUIRE(mediaTypeExtension("audio/mp3; codecs=mp3") == "mp3");
  REQUIRE(mediaTypeExtension(" IMAGE/PNG ") == "png");
  REQUIRE(!mediaTypeExtension("application/x-unknown"));
}
