#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/media.hpp"
#include "ai/protocols/utils/bedrock_media.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/messages.hpp"

namespace {

namespace bm = lazycode::ai::protocols::utils::bedrock_media;
namespace media = lazycode::ai::media;
namespace schema = lazycode::ai::schema;

using Json = lazycode::schema::Json;

const std::vector<uint8_t> RAW = {1, 2, 3};

schema::MediaPart partOf(media::Asset asset, std::optional<std::string> filename = std::nullopt) {
  return schema::MediaPart{std::move(asset), std::move(filename), std::nullopt, std::nullopt};
}

Json imageBlock(const std::string &format, const std::string &bytes = "AQID") {
  return Json{{"image", Json{{"format", format}, {"source", Json{{"bytes", bytes}}}}}};
}

Json audioBlock(const std::string &format, const Json &source) {
  return Json{{"audio", Json{{"format", format}, {"source", source}}}};
}

Json videoBlock(const std::string &format, const Json &source) {
  return Json{{"video", Json{{"format", format}, {"source", source}}}};
}

Json documentBlock(const std::string &format, const std::string &name, const std::string &bytes = "AQID") {
  return Json{{"document",
               Json{{"format", format}, {"name", name}, {"source", Json{{"bytes", bytes}}}}}};
}

}  // namespace

TEST_CASE("Bedrock media lowers image formats and rejects unsupported images", "[bedrock-media]") {
  std::set<std::string> names;
  const auto png = bm::lower(partOf(media::bytes(RAW, "image/png")), names);
  REQUIRE(png.hasValue());
  REQUIRE(png.value() == std::vector<Json>{imageBlock("png")});
  REQUIRE(names.empty());

  for (const auto &[mime, format] : std::vector<std::pair<std::string, std::string>>{
           {"image/jpeg", "jpeg"},
           {"image/jpg", "jpeg"},
           {"image/gif", "gif"},
           {"image/webp", "webp"},
           {"IMAGE/PNG", "png"},
       }) {
    const auto block = bm::lower(partOf(media::bytes(RAW, mime)), names);
    REQUIRE(block.hasValue());
    REQUIRE(block.value() == std::vector<Json>{imageBlock(format)});
  }

  const auto fromBase64 = bm::lower(partOf(media::base64("AQID", "image/png")), names);
  REQUIRE(fromBase64.hasValue());
  REQUIRE(fromBase64.value() == std::vector<Json>{imageBlock("png")});

  const auto invalidBase64 = bm::lower(partOf(media::base64("not base64!", "image/png")), names);
  REQUIRE(!invalidBase64.hasValue());
  REQUIRE(invalidBase64.error().message() == "Bedrock Converse media data must be valid base64");
  const auto &base64Reason = std::get<schema::InvalidRequest>(invalidBase64.error().reason);
  REQUIRE(base64Reason.cause.has_value());

  const auto url = bm::lower(partOf(media::url("https://example.test/a.png", "image/png")), names);
  REQUIRE(!url.hasValue());
  REQUIRE(url.error().message() ==
          "Bedrock Converse requires inline media (bytes or base64); url sources must be materialized first");

  const auto ref = bm::lower(partOf(media::ref("bedrock", "file-1", "image/png")), names);
  REQUIRE(!ref.hasValue());
  REQUIRE(ref.error().message() ==
          "Bedrock Converse requires inline media (bytes or base64); ref sources must be materialized first");

  const auto svg = bm::lower(partOf(media::bytes(RAW, "image/svg+xml")), names);
  REQUIRE(!svg.hasValue());
  REQUIRE(svg.error().message() == "Bedrock Converse does not support image media type image/svg+xml");

  const auto parameterized = bm::lower(partOf(media::bytes(RAW, "IMAGE/PNG; name=x")), names);
  REQUIRE(!parameterized.hasValue());
  REQUIRE(parameterized.error().message() ==
          "Bedrock Converse does not support image media type IMAGE/PNG; name=x");
  REQUIRE(names.empty());
}

TEST_CASE("Bedrock media lowers audio and video formats, inline or from S3", "[bedrock-media]") {
  std::set<std::string> names;
  const std::vector<std::pair<std::string, std::string>> audio = {
      {"audio/mpeg", "mp3"},      {"audio/mp3", "mp3"},       {"audio/wav", "wav"},
      {"audio/x-wav", "wav"},     {"audio/wave", "wav"},      {"audio/vnd.wave", "wav"},
      {"audio/opus", "opus"},     {"audio/aac", "aac"},       {"audio/x-aac", "x-aac"},
      {"audio/flac", "flac"},     {"audio/x-flac", "flac"},   {"audio/mp4", "mp4"},
      {"audio/ogg", "ogg"},       {"audio/mkv", "mkv"},       {"audio/mka", "mka"},
      {"audio/x-matroska", "mka"}, {"audio/m4a", "m4a"},      {"audio/x-m4a", "m4a"},
      {"audio/mpga", "mpga"},     {"audio/pcm", "pcm"},       {"audio/webm", "webm"},
  };
  for (const auto &[mime, format] : audio) {
    const auto block = bm::lower(partOf(media::bytes(RAW, mime)), names);
    REQUIRE(block.hasValue());
    REQUIRE(block.value() == std::vector<Json>{audioBlock(format, Json{{"bytes", "AQID"}})});
  }

  const auto parameterized = bm::lower(partOf(media::base64("AQID", "AUDIO/MPEG; codecs=mp3")), names);
  REQUIRE(parameterized.hasValue());
  REQUIRE(parameterized.value() == std::vector<Json>{audioBlock("mp3", Json{{"bytes", "AQID"}})});

  const auto spaced = bm::lower(partOf(media::base64("AQID", " audio/mpeg ; x")), names);
  REQUIRE(spaced.hasValue());
  REQUIRE(spaced.value() == std::vector<Json>{audioBlock("mp3", Json{{"bytes", "AQID"}})});

  const auto s3Audio =
      bm::lower(partOf(media::url("s3://bucket/audio.mp3", "audio/mpeg")), names);
  REQUIRE(s3Audio.hasValue());
  REQUIRE(s3Audio.value() ==
          std::vector<Json>{audioBlock("mp3", Json{{"s3Location", Json{{"uri", "s3://bucket/audio.mp3"}}}})});

  const auto httpsAudio =
      bm::lower(partOf(media::url("https://example.test/audio.mp3", "audio/mpeg")), names);
  REQUIRE(!httpsAudio.hasValue());
  REQUIRE(httpsAudio.error().message() ==
          "Bedrock Converse requires inline media (bytes or base64); url sources must be materialized first");

  const auto refAudio = bm::lower(partOf(media::ref("bedrock", "file-1", "audio/mpeg")), names);
  REQUIRE(!refAudio.hasValue());
  REQUIRE(refAudio.error().message() ==
          "Bedrock Converse requires inline media (bytes or base64); ref sources must be materialized first");

  const std::vector<std::pair<std::string, std::string>> video = {
      {"video/x-matroska", "mkv"}, {"video/quicktime", "mov"}, {"video/mp4", "mp4"},
      {"video/webm", "webm"},      {"video/x-flv", "flv"},     {"video/mpeg", "mpeg"},
      {"video/mpg", "mpg"},        {"video/x-ms-wmv", "wmv"},  {"video/3gpp", "three_gp"},
  };
  for (const auto &[mime, format] : video) {
    const auto block = bm::lower(partOf(media::bytes(RAW, mime)), names);
    REQUIRE(block.hasValue());
    REQUIRE(block.value() == std::vector<Json>{videoBlock(format, Json{{"bytes", "AQID"}})});
  }

  const auto s3Video = bm::lower(partOf(media::url("s3://bucket/clip.mp4", "video/mp4")), names);
  REQUIRE(s3Video.hasValue());
  REQUIRE(s3Video.value() ==
          std::vector<Json>{videoBlock("mp4", Json{{"s3Location", Json{{"uri", "s3://bucket/clip.mp4"}}}})});

  const auto httpsVideo =
      bm::lower(partOf(media::url("https://example.test/clip.mp4", "video/mp4")), names);
  REQUIRE(!httpsVideo.hasValue());
  REQUIRE(httpsVideo.error().message() ==
          "Bedrock Converse requires inline media (bytes or base64); url sources must be materialized first");

  const auto unknownAudio = bm::lower(partOf(media::bytes(RAW, "audio/unknown")), names);
  REQUIRE(!unknownAudio.hasValue());
  REQUIRE(unknownAudio.error().message() == "Bedrock Converse does not support media type audio/unknown");

  const auto unknownVideo = bm::lower(partOf(media::bytes(RAW, "VIDEO/AVI")), names);
  REQUIRE(!unknownVideo.hasValue());
  REQUIRE(unknownVideo.error().message() == "Bedrock Converse does not support media type VIDEO/AVI");
  REQUIRE(names.empty());
}

TEST_CASE("Bedrock media lowers documents with sanitized unique labels", "[bedrock-media]") {
  const std::vector<std::pair<std::string, std::string>> documents = {
      {"application/pdf", "pdf"},
      {"text/csv", "csv"},
      {"application/msword", "doc"},
      {"application/vnd.openxmlformats-officedocument.wordprocessingml.document", "docx"},
      {"application/vnd.ms-excel", "xls"},
      {"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", "xlsx"},
      {"text/html", "html"},
      {"text/plain", "txt"},
      {"text/markdown", "md"},
  };
  for (const auto &[mime, format] : documents) {
    std::set<std::string> names;
    const auto block = bm::lower(partOf(media::bytes(RAW, mime)), names);
    REQUIRE(block.hasValue());
    REQUIRE(block.value() == std::vector<Json>{documentBlock(format, "document")});
    REQUIRE(names == std::set<std::string>{"document"});
  }

  std::set<std::string> names;
  const auto s3Document = bm::lower(partOf(media::url("s3://bucket/doc.pdf", "application/pdf")), names);
  REQUIRE(!s3Document.hasValue());
  REQUIRE(s3Document.error().message() ==
          "Bedrock Converse requires inline media (bytes or base64); url sources must be materialized first");

  const auto parameterized = bm::lower(partOf(media::bytes(RAW, "text/plain; charset=utf-8")), names);
  REQUIRE(!parameterized.hasValue());
  REQUIRE(parameterized.error().message() ==
          "Bedrock Converse does not support media type text/plain; charset=utf-8");

  const auto unknown = bm::lower(partOf(media::bytes(RAW, "application/zip")), names);
  REQUIRE(!unknown.hasValue());
  REQUIRE(unknown.error().message() == "Bedrock Converse does not support media type application/zip");
}

TEST_CASE("Bedrock document labels sanitize, truncate, collide and announce renames", "[bedrock-media]") {
  {
    std::set<std::string> names;
    const auto first = bm::lower(partOf(media::bytes(RAW, "application/pdf"), "Report.Final?.pdf"), names);
    REQUIRE(first.hasValue());
    REQUIRE(first.value() ==
            std::vector<Json>{
                Json{{"text", "Attached file \"Report.Final?.pdf\" has document label \"Report Final\"."}},
                documentBlock("pdf", "Report Final"),
            });
    REQUIRE(names == std::set<std::string>{"Report Final"});

    const auto second = bm::lower(partOf(media::bytes(RAW, "application/pdf"), "Report.Final?.pdf"), names);
    REQUIRE(second.hasValue());
    REQUIRE(second.value() ==
            std::vector<Json>{
                Json{{"text", "Attached file \"Report.Final?.pdf\" has document label \"Report Final 2\"."}},
                documentBlock("pdf", "Report Final 2"),
            });

    const auto third = bm::lower(partOf(media::bytes(RAW, "application/pdf"), "Report.Final?.pdf"), names);
    REQUIRE(third.hasValue());
    REQUIRE(third.value() ==
            std::vector<Json>{
                Json{{"text", "Attached file \"Report.Final?.pdf\" has document label \"Report Final 3\"."}},
                documentBlock("pdf", "Report Final 3"),
            });
  }

  {
    std::set<std::string> names;
    const auto noNotice = bm::lower(partOf(media::bytes(RAW, "text/plain"), "report"), names);
    REQUIRE(noNotice.hasValue());
    REQUIRE(noNotice.value() == std::vector<Json>{documentBlock("txt", "report")});

    const auto fallback = bm::lower(partOf(media::bytes(RAW, "text/plain"), "???.txt"), names);
    REQUIRE(fallback.hasValue());
    REQUIRE(fallback.value() ==
            std::vector<Json>{
                Json{{"text", "Attached file \"???.txt\" has document label \"document\"."}},
                documentBlock("txt", "document"),
            });

    const auto empty = bm::lower(partOf(media::bytes(RAW, "text/plain"), ""), names);
    REQUIRE(empty.hasValue());
    REQUIRE(empty.value() ==
            std::vector<Json>{
                Json{{"text", "Attached file \"\" has document label \"document 2\"."}},
                documentBlock("txt", "document 2"),
            });

    const auto hidden = bm::lower(partOf(media::bytes(RAW, "text/plain"), ".hidden"), names);
    REQUIRE(hidden.hasValue());
    REQUIRE(hidden.value() ==
            std::vector<Json>{
                Json{{"text", "Attached file \".hidden\" has document label \"document 3\"."}},
                documentBlock("txt", "document 3"),
            });
  }

  {
    std::set<std::string> names = {"report", "report 2"};
    const auto collided = bm::lower(partOf(media::bytes(RAW, "text/plain"), "report.txt"), names);
    REQUIRE(collided.hasValue());
    REQUIRE(collided.value() ==
            std::vector<Json>{
                Json{{"text", "Attached file \"report.txt\" has document label \"report 3\"."}},
                documentBlock("txt", "report 3"),
            });
  }

  {
    std::set<std::string> names;
    const std::string longName = std::string(250, 'a') + ".pdf";
    const auto first = bm::lower(partOf(media::bytes(RAW, "application/pdf"), longName), names);
    REQUIRE(first.hasValue());
    REQUIRE(first.value().size() == 2);
    REQUIRE(first.value()[0] ==
            Json{{"text", "Attached file \"" + longName + "\" has document label \"" +
                               std::string(200, 'a') + "\"."}});
    REQUIRE(first.value()[1] == documentBlock("pdf", std::string(200, 'a')));

    const auto second = bm::lower(partOf(media::bytes(RAW, "application/pdf"), longName), names);
    REQUIRE(second.hasValue());
    const std::string suffixed = std::string(198, 'a') + " 2";
    REQUIRE(second.value()[1] == documentBlock("pdf", suffixed));
    REQUIRE(second.value()[0] ==
            Json{{"text", "Attached file \"" + longName + "\" has document label \"" + suffixed + "\"."}});
  }

  {
    std::set<std::string> names;
    const std::string sliced = std::string(199, 'b') + " c.txt";
    const auto block = bm::lower(partOf(media::bytes(RAW, "text/plain"), sliced), names);
    REQUIRE(block.hasValue());
    const std::string label = std::string(199, 'b');
    REQUIRE(block.value()[1] == documentBlock("txt", label));
    REQUIRE(block.value()[0] ==
            Json{{"text", "Attached file \"" + sliced + "\" has document label \"" + label + "\"."}});
  }

  {
    std::set<std::string> names;
    const auto dotted = bm::lower(partOf(media::bytes(RAW, "text/markdown"), "a.b.txt"), names);
    REQUIRE(dotted.hasValue());
    REQUIRE(dotted.value()[1] == documentBlock("md", "a b"));
    REQUIRE(dotted.value()[0] ==
            Json{{"text", "Attached file \"a.b.txt\" has document label \"a b\"."}});

    const auto quoted = bm::lower(partOf(media::bytes(RAW, "text/plain"), "a\"b.txt"), names);
    REQUIRE(quoted.hasValue());
    REQUIRE(quoted.value()[0] ==
            Json{{"text", "Attached file \"a\\\"b.txt\" has document label \"a b 2\"."}});
    REQUIRE(quoted.value()[1] == documentBlock("txt", "a b 2"));

    const auto unicode = bm::lower(partOf(media::bytes(RAW, "text/plain"), "\xC3\xA9.txt"), names);
    REQUIRE(unicode.hasValue());
    REQUIRE(unicode.value()[1] == documentBlock("txt", "document"));
  }
}
