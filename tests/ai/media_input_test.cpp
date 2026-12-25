#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/protocols/utils/media_input.hpp"
#include "util/base64.hpp"

namespace {

namespace mi = lazycode::ai::protocols::utils::media_input;
namespace schema = lazycode::ai::schema;
namespace media = lazycode::ai::media;
using Json = lazycode::schema::Json;

const std::vector<uint8_t> PNG = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0, 0, 0, 0};

schema::AIError makeInvalid(const std::string &message) {
  schema::InvalidRequest reason;
  reason.message = message;
  return schema::AIError{reason, std::nullopt};
}

}  // namespace

TEST_CASE("FormData appends text and blob parts in order", "[media-input]") {
  mi::FormData form;
  form.append("prompt", "make it blue");
  const std::vector<uint8_t> bytes = {1, 2, 3};
  mi::Blob original = mi::blob(bytes, "image/png");
  form.append("image", original, "image.png");
  REQUIRE(form.parts.size() == 2);
  REQUIRE(form.parts[0].name == "prompt");
  REQUIRE(std::get<std::string>(form.parts[0].value) == "make it blue");
  REQUIRE(!form.parts[0].filename.has_value());
  REQUIRE(form.parts[1].name == "image");
  REQUIRE(form.parts[1].filename == std::optional<std::string>("image.png"));
  const auto &stored = std::get<mi::Blob>(form.parts[1].value);
  REQUIRE(stored.data == bytes);
  REQUIRE(stored.mediaType == "image/png");

  // blob copies its input.
  auto copy = mi::blob(bytes, "application/octet-stream");
  REQUIRE(copy.data == bytes);
  REQUIRE(copy.mediaType == "application/octet-stream");
  copy.data.push_back(4);
  REQUIRE(original.data == bytes);
}

TEST_CASE("inlineBytes decodes inline payloads and rejects remote sources", "[media-input]") {
  const auto bytesAsset = media::bytes(PNG, "image/png");
  const auto fromBytes = mi::inlineBytes("route", bytesAsset);
  REQUIRE(fromBytes.hasValue());
  REQUIRE(fromBytes.value() == PNG);

  const std::string encoded = lazycode::util::bytesToBase64(std::vector<uint8_t>{1, 2, 3});
  const auto base64Asset = media::base64(encoded, "image/png");
  const auto decoded = mi::inlineBytes("route", base64Asset);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == std::vector<uint8_t>{1, 2, 3});

  const auto urlAsset = media::url("https://example.test/image.png");
  const auto rejectedUrl = mi::inlineBytes("route", urlAsset);
  REQUIRE(!rejectedUrl.hasValue());
  REQUIRE(rejectedUrl.error().message() ==
          "route requires inline media (bytes or base64); url sources must be materialized first");

  const auto refAsset = media::ref("openai", "file_1", "image/png");
  const auto rejectedRef = mi::inlineBytes("route", refAsset);
  REQUIRE(!rejectedRef.hasValue());
  REQUIRE(rejectedRef.error().message() ==
          "route requires inline media (bytes or base64); ref sources must be materialized first");

  const auto bad = media::base64("not base64!", "image/png");
  const auto rejectedBad = mi::inlineBytes("route", bad);
  REQUIRE(!rejectedBad.hasValue());
  REQUIRE(rejectedBad.error().message() == "route media contains invalid base64 data");
  const auto &reason = std::get<schema::InvalidRequest>(rejectedBad.error().reason);
  REQUIRE(reason.cause.has_value());
}

TEST_CASE("query validates scalars and scalar arrays and stringifies values", "[media-input]") {
  const Json values = {
      {"text", "hello"},
      {"count", 42},
      {"ratio", 1.5},
      {"whole", 2.0},
      {"flag", true},
      {"off", false},
      {"empty", Json::array()},
      {"tags", Json::array({"a", 1, false})},
  };
  const auto result = mi::query("route", values);
  REQUIRE(result.hasValue());
  const auto &query = result.value();
  REQUIRE(std::get<std::string>(query.at("text")) == "hello");
  REQUIRE(std::get<std::string>(query.at("count")) == "42");
  REQUIRE(std::get<std::string>(query.at("ratio")) == "1.5");
  REQUIRE(std::get<std::string>(query.at("whole")) == "2");
  REQUIRE(std::get<std::string>(query.at("flag")) == "true");
  REQUIRE(std::get<std::string>(query.at("off")) == "false");
  REQUIRE(std::get<std::vector<std::string>>(query.at("empty")).empty());
  REQUIRE(std::get<std::vector<std::string>>(query.at("tags")) ==
          std::vector<std::string>{"a", "1", "false"});
  // An absent key behaves like an undefined entry.
  REQUIRE(query.find("missing") == query.end());

  const auto objectValue = mi::query("route", Json{{"bad", Json{{"a", 1}}}});
  REQUIRE(!objectValue.hasValue());
  REQUIRE(objectValue.error().message() == "route cannot send \"bad\" as a query parameter");

  const auto nullValue = mi::query("route", Json{{"bad", nullptr}});
  REQUIRE(!nullValue.hasValue());
  REQUIRE(nullValue.error().message() == "route cannot send \"bad\" as a query parameter");

  const auto nested = mi::query("route", Json{{"bad", Json::array({1, Json::array({2})})}});
  REQUIRE(!nested.hasValue());
  REQUIRE(nested.error().message() == "route cannot send \"bad\" as a query parameter");
}

TEST_CASE("refID forwards only the matching provider reference", "[media-input]") {
  const auto ref = media::ref("google", "files/abc", "image/png");
  REQUIRE(mi::refID(ref, "google") == std::optional<std::string>("files/abc"));
  REQUIRE(!mi::refID(ref, "openai").has_value());
  const auto bytesAsset = media::bytes(PNG, "image/png");
  REQUIRE(!mi::refID(bytesAsset, "google").has_value());
}

TEST_CASE("decodedAsset decodes base64 and sniffs missing media types", "[media-input]") {
  const auto invalid = [](const std::string &message, std::optional<schema::Defect>) { return makeInvalid(message); };
  const std::string encoded = lazycode::util::bytesToBase64(PNG);

  media::AssetOptions options;
  options.info = media::Info{.format = "png"};
  const auto sniffed = mi::decodedAsset(invalid, "result", encoded, std::nullopt, options);
  REQUIRE(sniffed.hasValue());
  REQUIRE(sniffed->mediaType == "image/png");
  REQUIRE(std::get<media::BytesSource>(sniffed->source).data == PNG);
  REQUIRE(sniffed->info.has_value());
  REQUIRE(sniffed->info->format == std::optional<std::string>("png"));

  const auto declared = mi::decodedAsset(invalid, "result", encoded, "image/x-custom");
  REQUIRE(declared.hasValue());
  REQUIRE(declared->mediaType == "image/x-custom");

  std::string recordedMessage;
  std::optional<schema::Defect> recordedCause;
  const auto recorder = [&](const std::string &message, std::optional<schema::Defect> cause) {
    recordedMessage = message;
    recordedCause = std::move(cause);
    return makeInvalid(message);
  };
  const auto failed = mi::decodedAsset(recorder, "result", "not base64!", "image/png");
  REQUIRE(!failed.hasValue());
  REQUIRE(recordedMessage == "result contains invalid base64 data");
  REQUIRE(recordedCause.has_value());
  REQUIRE(failed.error().message() == "result contains invalid base64 data");
}

TEST_CASE("imageOutput prefers b64_json, decodes data URLs and keeps remote URLs", "[media-input]") {
  const auto invalid = [](const std::string &message, std::optional<schema::Defect>) { return makeInvalid(message); };
  const std::string encoded = lazycode::util::bytesToBase64(PNG);

  const auto fromB64 = mi::imageOutput(invalid, "result 0", mi::ImageOutputItem{encoded, "https://example.test/a.png"},
                                       "image/png");
  REQUIRE(fromB64.hasValue());
  REQUIRE(std::holds_alternative<media::BytesSource>(fromB64->source));
  REQUIRE(std::get<media::BytesSource>(fromB64->source).data == PNG);
  REQUIRE(fromB64->mediaType == "image/png");

  // An empty b64_json is falsy and falls through to the URL.
  const auto emptyB64 = mi::imageOutput(invalid, "result 0",
                                        mi::ImageOutputItem{"", "https://example.test/a.png"}, "image/png");
  REQUIRE(emptyB64.hasValue());
  REQUIRE(std::holds_alternative<media::UrlSource>(emptyB64->source));
  const auto &urlSource = std::get<media::UrlSource>(emptyB64->source);
  REQUIRE(urlSource.url == "https://example.test/a.png");
  REQUIRE(urlSource.mediaType == std::optional<std::string>("image/png"));

  media::AssetOptions options;
  options.info = media::Info{.format = "png"};
  const auto dataUrl = mi::imageOutput(invalid, "result 0",
                                       mi::ImageOutputItem{std::nullopt, "data:image/webp;base64," + encoded},
                                       "image/png", options);
  REQUIRE(dataUrl.hasValue());
  REQUIRE(std::holds_alternative<media::Base64Source>(dataUrl->source));
  REQUIRE(dataUrl->mediaType == "image/webp");
  REQUIRE(dataUrl->info.has_value());

  const auto badDataUrl = mi::imageOutput(invalid, "result 0",
                                          mi::ImageOutputItem{std::nullopt, "data:image/png,hello"},
                                          std::nullopt);
  REQUIRE(!badDataUrl.hasValue());
  REQUIRE(badDataUrl.error().message() == "result 0 has an invalid data URL");

  // The `data:` scheme check is case-sensitive, like startsWith.
  const auto upperData = mi::imageOutput(invalid, "result 0",
                                         mi::ImageOutputItem{std::nullopt, "DATA:image/png;base64," + encoded},
                                         std::nullopt);
  REQUIRE(upperData.hasValue());
  REQUIRE(std::holds_alternative<media::UrlSource>(upperData->source));

  const auto neither = mi::imageOutput(invalid, "result 0", mi::ImageOutputItem{"", ""}, std::nullopt);
  REQUIRE(!neither.hasValue());
  REQUIRE(neither.error().message() == "result 0 has neither image data nor a URL");

  const auto absent = mi::imageOutput(invalid, "result 0", mi::ImageOutputItem{}, std::nullopt);
  REQUIRE(!absent.hasValue());
  REQUIRE(absent.error().message() == "result 0 has neither image data nor a URL");
}

TEST_CASE("appendFields appends strings, JSON and repeated scalar arrays", "[media-input]") {
  mi::FormData form;
  Json fields = Json::object();
  fields["text"] = "hello";
  fields["count"] = 3;
  fields["flag"] = true;
  fields["missing"] = nullptr;
  fields["nested"] = Json{{"a", 1}};
  mi::AppendFieldsOptions options;
  mi::appendFields(form, fields, options);
  REQUIRE(form.parts.size() == 5);
  const auto &parts = form.parts;
  REQUIRE(parts[0].name == "count");
  REQUIRE(std::get<std::string>(parts[0].value) == "3");
  REQUIRE(parts[1].name == "flag");
  REQUIRE(std::get<std::string>(parts[1].value) == "true");
  REQUIRE(parts[2].name == "missing");
  REQUIRE(std::get<std::string>(parts[2].value) == "null");
  REQUIRE(parts[3].name == "nested");
  REQUIRE(std::get<std::string>(parts[3].value) == "{\"a\":1}");
  REQUIRE(parts[4].name == "text");
  REQUIRE(std::get<std::string>(parts[4].value) == "hello");

  // Overlay deep-merges and reserved keys cannot be replaced.
  mi::FormData mergedForm;
  Json base = Json{{"a", Json{{"x", 1}, {"y", 2}}}, {"keep", "base"}, {"model", "base"}};
  mi::AppendFieldsOptions mergedOptions;
  mergedOptions.overlay = Json{{"a", Json{{"y", 9}, {"z", 3}}}, {"model", "overridden"}};
  mergedOptions.reserved = {"model"};
  mi::appendFields(mergedForm, base, mergedOptions);
  REQUIRE(mergedForm.parts.size() == 3);
  REQUIRE(mergedForm.parts[0].name == "a");
  REQUIRE(std::get<std::string>(mergedForm.parts[0].value) == "{\"x\":1,\"y\":9,\"z\":3}");
  REQUIRE(mergedForm.parts[1].name == "keep");
  REQUIRE(std::get<std::string>(mergedForm.parts[1].value) == "base");
  REQUIRE(mergedForm.parts[2].name == "model");
  REQUIRE(std::get<std::string>(mergedForm.parts[2].value) == "base");

  // Repeated arrays use key[] or key and skip non-scalar arrays.
  for (const auto &[mode, expectedName] :
       std::vector<std::pair<mi::RepeatArrays, std::string>>{
           {mi::RepeatArrays::brackets, "tags[]"}, {mi::RepeatArrays::plain, "tags"}}) {
    mi::FormData arrayForm;
    Json arrayFields = Json{{"tags", Json::array({"a", 1, false})},
                            {"empty", Json::array()},
                            {"objects", Json::array({Json{{"a", 1}}})}};
    mi::AppendFieldsOptions arrayOptions;
    arrayOptions.repeatArrays = mode;
    mi::appendFields(arrayForm, arrayFields, arrayOptions);
    // An empty scalar array repeats zero times and produces no part; objects
    // is not a scalar array and falls back to JSON. Keys are sorted.
    REQUIRE(arrayForm.parts.size() == 4);
    REQUIRE(arrayForm.parts[0].name == "objects");
    REQUIRE(std::get<std::string>(arrayForm.parts[0].value) == "[{\"a\":1}]");
    REQUIRE(arrayForm.parts[1].name == expectedName);
    REQUIRE(std::get<std::string>(arrayForm.parts[1].value) == "a");
    REQUIRE(arrayForm.parts[2].name == expectedName);
    REQUIRE(std::get<std::string>(arrayForm.parts[2].value) == "1");
    REQUIRE(arrayForm.parts[3].name == expectedName);
    REQUIRE(std::get<std::string>(arrayForm.parts[3].value) == "false");
  }

  // Without repeatArrays, scalar arrays are JSON-encoded like any other value.
  mi::FormData plainForm;
  Json arrayFields = Json{{"tags", Json::array({"a", 1})}};
  mi::appendFields(plainForm, arrayFields, mi::AppendFieldsOptions{});
  REQUIRE(plainForm.parts.size() == 1);
  REQUIRE(plainForm.parts[0].name == "tags");
  REQUIRE(std::get<std::string>(plainForm.parts[0].value) == "[\"a\",1]");
}
