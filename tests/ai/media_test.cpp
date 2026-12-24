#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/media_io.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/providers/anthropic.hpp"
#include "ai/route/client.hpp"
#include "ai/route/executor.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/tools.hpp"
#include "ai/text.hpp"
#include "ai/utils/media_type.hpp"
#include "support/awaitable.hpp"
#include "util/base64.hpp"
#include "util/stream.hpp"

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

namespace mio = lazycode::ai::media_io;
namespace client = lazycode::ai::route::client;
namespace executor = lazycode::ai::route::executor;
namespace model = lazycode::ai::model;
namespace provider = lazycode::ai::provider;
namespace providers = lazycode::ai::providers;
namespace schema = lazycode::ai::schema;
namespace text = lazycode::ai::text;

using ResponseResult = lazycode::Result<executor::HttpResponse, schema::AIError>;

template <class T>
asio::awaitable<std::optional<T>> optionalResult(asio::awaitable<T> work) {
  co_return std::optional<T>(co_await std::move(work));
}

executor::HttpResponse makeResponse(const executor::HttpRequest &request, int status,
                                    std::map<std::string, std::string> headers, std::string body) {
  executor::HttpResponse response;
  response.request = request;
  response.status = status;
  response.headers = std::move(headers);
  response.stream = lazycode::util::fromArray<std::string, schema::AIError>({std::move(body)});
  return response;
}

std::string pathOf(const std::string &url) {
  const std::size_t scheme = url.find("://");
  const std::size_t slash = url.find('/', scheme == std::string::npos ? 0 : scheme + 3);
  return slash == std::string::npos ? "/" : url.substr(slash);
}

executor::Execute unusedExecutor(int *calls = nullptr) {
  return [calls](const executor::HttpRequest &, const executor::HttpMiddleware &,
                 const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    if (calls != nullptr) *calls += 1;
    schema::InvalidRequest reason;
    reason.message = "unexpected network request";
    co_return ResponseResult::err(schema::AIError{reason, std::nullopt});
  };
}

struct TempDir {
  std::filesystem::path path;
  TempDir() {
    static std::atomic<unsigned long long> counter{0};
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    path = std::filesystem::temp_directory_path() /
           ("lazycode-media-test-" + std::to_string(stamp) + "-" + std::to_string(counter.fetch_add(1)));
    std::filesystem::create_directories(path);
  }
  ~TempDir() {
    std::error_code ignored;
    std::filesystem::remove_all(path, ignored);
  }
};

void writeBytes(const std::filesystem::path &path, const std::vector<uint8_t> &data) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
}

std::vector<uint8_t> readBytes(const std::filesystem::path &path) {
  std::ifstream input(path, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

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

TEST_CASE("rejects local file references as request errors without breaking construction or decoding", "[ai-media]") {
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("test")};
  auto built = providers::anthropic::model("claude-sonnet-4-6", settings);
  REQUIRE(built.hasValue());
  const model::Model value = std::move(built).value();

  const auto restoredResult = decode<Asset>(Json::parse(R"({
    "source": {"type": "url", "url": " FILE:/C:/clips/video.mp4", "mediaType": "video/mp4"}
  })"));
  REQUIRE(restoredResult);
  const Asset restored = restoredResult.value();

  const std::vector<Asset> assets = {
      url("file:///Users/example/clip.mp4", "video/mp4"),
      ref("openai", "file:///Users/example/clip.mp4", "video/mp4"),
      restored,
  };
  for (const Asset &asset : assets) {
    text::RequestInput input;
    input.model = value;
    input.prompt = encode(schema::MediaPart{asset});
    const auto compiled = runAwaitable(client::compileRequest(text::request(input)));
    REQUIRE(!compiled);
    REQUIRE(schema::tag(compiled.error().reason) == "InvalidRequest");
    REQUIRE(compiled.error().message().find("ai.file(path)") != std::string::npos);
  }

  schema::ToolCallPart call;
  call.id = "read";
  call.name = "read";
  call.input = Json::object();
  const Json fileResult = Json::array({Json{{"type", "file"},
                                            {"uri", "file:///Users/example/clip.mp4"},
                                            {"mime", "video/mp4"}}});
  schema::ToolResultPart result;
  result.id = "read";
  result.name = "read";
  result.result = schema::makeToolResultValue(fileResult, "content");
  text::RequestInput input;
  input.model = value;
  input.messages = {schema::makeAssistant(Json::array({encode(call)})), schema::makeTool({result})};
  const auto compiled = runAwaitable(client::compileRequest(text::request(input)));
  REQUIRE(!compiled);
  REQUIRE(schema::tag(compiled.error().reason) == "InvalidRequest");
  REQUIRE(compiled.error().message().find("ai.file(path)") != std::string::npos);

  const auto refAsset = ref("google", "gs://bucket/clip.mp4");
  REQUIRE(std::get<RefSource>(refAsset.source).id == "gs://bucket/clip.mp4");
  const auto urlAsset = url("https://example.test/clip.mp4");
  REQUIRE(std::get<UrlSource>(urlAsset.source).url == "https://example.test/clip.mp4");
}

TEST_CASE("materializes url assets through the request executor once", "[ai-media]") {
  std::vector<executor::HttpRequest> requests;
  executor::Execute execute = [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                                  const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    requests.push_back(request);
    co_return ResponseResult::ok(makeResponse(request, 200, {{"content-type", "image/png"}},
                                              std::string(PNG.begin(), PNG.end())));
  };

  const Json native = Json{{"example", {{"id", "gen_1"}}}};
  AssetOptions options;
  options.native = native;
  options.headers = std::map<std::string, std::string>{{"authorization", "Bearer media"}};
  const Asset asset = url("https://cdn.example.test/generated", std::nullopt, 42, options);

  auto first = runAwaitable(mio::bytes(asset, execute));
  REQUIRE(first);
  auto second = runAwaitable(mio::bytes(asset, execute));
  REQUIRE(second);
  REQUIRE(second.value() == first.value());
  REQUIRE(first.value() == PNG);
  REQUIRE(asset.state().bytes.has_value());

  auto encoded = runAwaitable(mio::base64(asset, execute));
  REQUIRE(encoded);
  REQUIRE(encoded.value() == PNG_BASE64);
  auto dataUrl = runAwaitable(mio::dataUrl(asset, execute));
  REQUIRE(dataUrl);
  REQUIRE(dataUrl.value() == "data:application/octet-stream;base64," + PNG_BASE64);

  auto ownedResult = runAwaitable(optionalResult(mio::materialize(asset, execute)));
  REQUIRE(ownedResult);
  REQUIRE(*ownedResult);
  const Asset owned = ownedResult->value();
  REQUIRE(owned.source == Source{BytesSource{PNG, "image/png"}});
  REQUIRE(owned.mediaType == "image/png");
  REQUIRE(owned.kind() == Kind::image);
  REQUIRE(!owned.expiresAt().has_value());
  REQUIRE(owned.native == std::optional<Json>(native));

  auto againResult = runAwaitable(optionalResult(mio::materialize(owned, execute)));
  REQUIRE(againResult);
  REQUIRE(*againResult);
  REQUIRE(againResult->value() == owned);

  REQUIRE(requests.size() == 1);
  REQUIRE(requests[0].url == "https://cdn.example.test/generated");
  REQUIRE(requests[0].headers.at("authorization") == "Bearer media");
}

TEST_CASE("caches decoded base64 bytes and encodes owned bytes lazily", "[ai-media]") {
  int calls = 0;
  executor::Execute execute = unusedExecutor(&calls);

  const Asset fromBase64 = base64("AQID", "image/png");
  auto decoded = runAwaitable(mio::bytes(fromBase64, execute));
  REQUIRE(decoded);
  REQUIRE(decoded.value() == std::vector<uint8_t>{1, 2, 3});
  auto decodedAgain = runAwaitable(mio::bytes(fromBase64, execute));
  REQUIRE(decodedAgain);
  REQUIRE(decodedAgain.value() == decoded.value());
  REQUIRE(fromBase64.state().bytes.has_value());
  auto encodedFromBase64 = runAwaitable(mio::base64(fromBase64, execute));
  REQUIRE(encodedFromBase64);
  REQUIRE(encodedFromBase64.value() == "AQID");

  const Asset fromBytes = bytes({1, 2, 3}, "image/png");
  REQUIRE(!fromBytes.state().base64.has_value());
  auto encoded = runAwaitable(mio::base64(fromBytes, execute));
  REQUIRE(encoded);
  REQUIRE(encoded.value() == "AQID");
  auto encodedAgain = runAwaitable(mio::base64(fromBytes, execute));
  REQUIRE(encodedAgain);
  REQUIRE(encodedAgain.value() == encoded.value());
  REQUIRE(fromBytes.state().base64.has_value());
  auto dataUrl = runAwaitable(mio::dataUrl(fromBytes, execute));
  REQUIRE(dataUrl);
  REQUIRE(dataUrl.value() == "data:image/png;base64,AQID");

  auto invalid = runAwaitable(mio::bytes(base64("not base64!", "image/png"), execute));
  REQUIRE(!invalid);
  REQUIRE(schema::tag(invalid.error().reason) == "InvalidRequest");
  auto providerRef = runAwaitable(mio::bytes(ref("openai", "file_1"), execute));
  REQUIRE(!providerRef);
  REQUIRE(schema::tag(providerRef.error().reason) == "InvalidRequest");
  REQUIRE(calls == 0);
}

TEST_CASE("serializes assets inside messages and restores them as Media.Asset", "[ai-media]") {
  Info info;
  info.width = 1;
  info.height = 1;
  AssetOptions base64Options;
  base64Options.info = info;
  schema::UserMessage user;
  user.content.push_back(
      schema::MediaPart{base64("AQID", "image/png", base64Options), "a.png", std::nullopt, std::nullopt});
  user.content.push_back(schema::MediaPart{url("https://example.test/b.pdf", "application/pdf", 7), std::nullopt,
                                           std::nullopt, std::nullopt});

  const std::string json = encode(schema::Message(user)).dump();
  REQUIRE(json.find("null") == std::string::npos);
  auto decoded = decode<schema::Message>(Json::parse(json));
  REQUIRE(decoded);
  const schema::Message &restored = decoded.value();
  REQUIRE(schema::role(restored) == "user");
  const auto *message = std::get_if<schema::UserMessage>(&restored);
  REQUIRE(message != nullptr);

  std::vector<schema::MediaPart> parts;
  for (const auto &part : message->content) {
    if (const auto *mediaPart = std::get_if<schema::MediaPart>(&part)) parts.push_back(*mediaPart);
  }
  REQUIRE(parts.size() == 2);
  REQUIRE(parts[0].media.source == Source{Base64Source{"AQID", "image/png"}});
  REQUIRE(parts[0].media.info.has_value());
  REQUIRE(parts[0].media.info->width == 1);
  REQUIRE(parts[0].media.info->height == 1);
  REQUIRE(parts[0].filename == std::optional<std::string>("a.png"));
  REQUIRE(parts[1].media.kind() == Kind::document);
  REQUIRE(parts[1].media.expiresAt() == 7);
}

TEST_CASE("keeps url download headers off cross-origin redirects", "[ai-media]") {
  struct Seen {
    std::string url;
    std::optional<std::string> key;
  };
  std::vector<Seen> seen;
  executor::Execute execute = [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                                  const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    const auto it = request.headers.find("x-goog-api-key");
    seen.push_back(Seen{request.url, it == request.headers.end() ? std::nullopt : std::optional<std::string>(it->second)});
    const std::string path = pathOf(request.url);
    if (path == "/file") {
      co_return ResponseResult::ok(makeResponse(request, 302, {{"location", "/moved"}}, ""));
    }
    if (path == "/moved") {
      co_return ResponseResult::ok(
          makeResponse(request, 307, {{"location", "https://cdn.test/video.mp4"}}, ""));
    }
    co_return ResponseResult::ok(makeResponse(request, 200, {{"content-type", "image/png"}},
                                              std::string(PNG.begin(), PNG.end())));
  };
  AssetOptions options;
  options.headers = std::map<std::string, std::string>{{"x-goog-api-key", "media-secret"}};
  const Asset asset = url("https://issuer.test/file", std::nullopt, std::nullopt, options);
  auto downloaded = runAwaitable(mio::bytes(asset, execute));
  REQUIRE(downloaded);
  REQUIRE(downloaded.value() == PNG);
  REQUIRE(seen.size() == 3);
  REQUIRE(seen[0].url == "https://issuer.test/file");
  REQUIRE(seen[0].key == std::string("media-secret"));
  REQUIRE(seen[1].url == "https://issuer.test/moved");
  REQUIRE(seen[1].key == std::string("media-secret"));
  REQUIRE(seen[2].url == "https://cdn.test/video.mp4");
  REQUIRE(!seen[2].key.has_value());
}

TEST_CASE("fails url downloads with non-2xx status as a typed AIError keeping http and body", "[ai-media]") {
  const std::string body = Json{{"error", {{"message", "file expired"}}}}.dump();
  executor::Execute execute = [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                                  const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    co_return ResponseResult::ok(makeResponse(request, 404, {{"content-type", "application/json"}}, body));
  };
  auto failed = runAwaitable(mio::bytes(url("https://cdn.example.test/expired.png"), execute));
  REQUIRE(!failed);
  const schema::AIError &error = failed.error();
  REQUIRE(error.message().find("file expired") != std::string::npos);
  const auto http = schema::http(error.reason);
  REQUIRE(http.has_value());
  REQUIRE(http->status == 404);
  REQUIRE(http->url == "https://cdn.example.test/expired.png");
  REQUIRE(schema::fields(error.reason).body == std::optional<std::string>(body));
}

TEST_CASE("reads files with sniffed media types and writes materialized assets", "[ai-media]") {
  int calls = 0;
  executor::Execute execute = unusedExecutor(&calls);
  TempDir dir;

  const std::filesystem::path source = dir.path / "source.bin";
  writeBytes(source, PNG);
  auto loaded = runAwaitable(optionalResult(mio::file(source.string())));
  REQUIRE(loaded);
  REQUIRE(*loaded);
  REQUIRE(loaded->value().mediaType == "image/png");
  REQUIRE(loaded->value().source == Source{BytesSource{PNG, "image/png"}});

  const std::filesystem::path plain = dir.path / "notes.md";
  writeBytes(plain, fromText("# hi"));
  auto notes = runAwaitable(optionalResult(mio::file(plain.string())));
  REQUIRE(notes);
  REQUIRE(*notes);
  REQUIRE(notes->value().mediaType == "text/markdown");

  const std::vector<std::pair<std::string, std::string>> extensions = {
      {"photo.avif", "image/avif"},
      {"photo.HEIC", "image/heic"},
      {"photo.heif", "image/heif"},
      {"clip.mov", "video/quicktime"},
  };
  for (const auto &[name, mediaType] : extensions) {
    const std::filesystem::path path = dir.path / name;
    writeBytes(path, {1, 2, 3});
    auto asset = runAwaitable(optionalResult(mio::file(path.string())));
    REQUIRE(asset);
    REQUIRE(*asset);
    REQUIRE(asset->value().mediaType == mediaType);
  }

  const std::filesystem::path target = dir.path / "copy.png";
  auto written = runAwaitable(mio::write(base64("AQID", "image/png"), target.string(), execute));
  REQUIRE(written);
  REQUIRE(readBytes(target) == std::vector<uint8_t>{1, 2, 3});

  auto missing = runAwaitable(optionalResult(mio::file((dir.path / "missing.png").string())));
  REQUIRE(missing);
  REQUIRE(!*missing);
  REQUIRE(schema::tag(missing->error().reason) == "InvalidRequest");
  REQUIRE(calls == 0);
}

TEST_CASE("streams a URL download into place and leaves an existing file alone when the download fails",
          "[ai-media]") {
  TempDir dir;
  const std::filesystem::path target = dir.path / "clip.mp4";
  executor::Execute execute = [&](const executor::HttpRequest &request, const executor::HttpMiddleware &,
                                  const executor::ExecuteOptions &) -> asio::awaitable<ResponseResult> {
    if (request.url.ends_with("/ok.mp4")) {
      const std::string body{static_cast<char>(7), static_cast<char>(8), static_cast<char>(9)};
      co_return ResponseResult::ok(makeResponse(request, 200, {{"content-type", "video/mp4"}}, body));
    }
    co_return ResponseResult::ok(makeResponse(request, 404, {}, "file expired"));
  };

  auto ok = runAwaitable(mio::write(url("https://cdn.example.test/ok.mp4"), target.string(), execute));
  REQUIRE(ok);
  REQUIRE(readBytes(target) == std::vector<uint8_t>{7, 8, 9});

  auto expired = runAwaitable(mio::write(url("https://cdn.example.test/expired.mp4"), target.string(), execute));
  REQUIRE(!expired);
  const auto http = schema::http(expired.error().reason);
  REQUIRE(http.has_value());
  REQUIRE(http->status == 404);
  REQUIRE(readBytes(target) == std::vector<uint8_t>{7, 8, 9});

  std::vector<std::string> entries;
  for (const auto &entry : std::filesystem::directory_iterator(dir.path)) {
    entries.push_back(entry.path().filename().string());
  }
  REQUIRE(entries == std::vector<std::string>{"clip.mp4"});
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

TEST_CASE("request media parts accept plain data", "[ai-media]") {
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("test")};
  auto built = providers::anthropic::model("claude-sonnet-4-6", settings);
  REQUIRE(built.hasValue());
  text::RequestInput input;
  input.model = std::move(built).value();
  input.prompt = Json::array({
      Json{{"type", "text"}, {"text", "Describe these"}},
      Json{{"type", "media"}, {"media", PNG}, {"filename", "a.png"}},
      Json{{"type", "media"}, {"media", "AQID"}, {"mediaType", "application/pdf"}},
      encode(schema::MediaPart{url("https://example.test/a.png")}),
  });

  const auto request = text::request(input);
  REQUIRE(request.messages.size() == 1);
  const auto *user = std::get_if<schema::UserMessage>(&request.messages[0]);
  REQUIRE(user != nullptr);
  REQUIRE(user->content.size() == 4);
  std::vector<schema::MediaPart> parts;
  for (const auto &part : user->content) {
    if (const auto *mediaPart = std::get_if<schema::MediaPart>(&part)) parts.push_back(*mediaPart);
  }
  REQUIRE(parts.size() == 3);
  REQUIRE(parts[0].media.source == Source{BytesSource{PNG, "image/png"}});
  REQUIRE(parts[0].media.mediaType == "image/png");
  REQUIRE(parts[0].filename == std::optional<std::string>("a.png"));
  REQUIRE(parts[1].media.source == Source{Base64Source{"AQID", "application/pdf"}});
  REQUIRE(!parts[1].filename.has_value());
  REQUIRE(parts[2].media.source == Source{UrlSource{"https://example.test/a.png", std::nullopt, std::nullopt}});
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
