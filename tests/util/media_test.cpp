#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "util/media.hpp"

using namespace lazycode::util::media;

namespace {

using Row = std::pair<std::string, std::vector<std::string>>;

std::vector<Row> files(const std::string &text, const std::string &directory = "/work/app",
                       const std::optional<std::string> &home = std::string("/home/me")) {
  const auto mentions = mentionedAssets({text}, directory, home);
  std::vector<Row> rows;
  for (const auto &mention : mentions[0]) rows.emplace_back(mention.text, mention.candidates);
  return rows;
}

std::string fence() { return "```"; }

}  // namespace

TEST_CASE("names images, videos and audio in code, words and links, each once", "[media]") {
  const std::vector<Row> expected = {
      {"out/a.png", {"/work/app/out/a.png"}},
      {"renders/clip.mp4", {"/work/app/renders/clip.mp4"}},
      {"voice.mp3", {"/work/app/voice.mp3"}},
  };
  REQUIRE(files("Saved `out/a.png`, then out/a.png again, [the clip](renders/clip.mp4) and voice.mp3. Not notes.md.") ==
          expected);
}

TEST_CASE("tries the forms agents get wrong after the path as written", "[media]") {
  const std::vector<Row> expected = {
      {"/out/a.png", {"/out/a.png", "/work/app/out/a.png"}},
      {"app/out/b.png", {"/work/app/app/out/b.png", "/work/app/out/b.png"}},
      {"/tmp/app/c.png", {"/tmp/app/c.png", "/work/app/tmp/app/c.png", "/work/app/c.png"}},
  };
  REQUIRE(files("`/out/a.png` and `app/out/b.png` and `/tmp/app/c.png`") == expected);
}

TEST_CASE("looks for a bare name in the folder named before it first", "[media]") {
  const std::vector<Row> expected = {
      {"a.png", {"/home/me/renders/a.png", "/work/app/a.png"}},
      {"/abs/b.png", {"/abs/b.png", "/work/app/abs/b.png"}},
  };
  REQUIRE(files("Wrote to `~/renders/`:\n- `a.png`\n- `/abs/b.png`") == expected);
}

TEST_CASE("lists each text on its own, carrying a folder named in one into the next", "[media]") {
  const auto texts = std::vector<std::string>{
      "Wrote to `~/renders/`, see `a.png`.",
      "Again `a.png` and `b.png`.",
      fence() + "sh\nopen c.png",
      "Then `d.png`.",
  };
  std::vector<std::vector<std::pair<std::string, std::string>>> actual;
  for (const auto &mentions : mentionedAssets(texts, "/work/app", "/home/me")) {
    std::vector<std::pair<std::string, std::string>> rows;
    for (const auto &mention : mentions) {
      if (!mention.candidates.empty()) rows.emplace_back(mention.text, mention.candidates[0]);
    }
    actual.push_back(std::move(rows));
  }
  const std::vector<std::vector<std::pair<std::string, std::string>>> expected = {
      {{"a.png", "/home/me/renders/a.png"}},
      {{"a.png", "/home/me/renders/a.png"}, {"b.png", "/home/me/renders/b.png"}},
      {},
      {{"d.png", "/home/me/renders/d.png"}},
  };
  REQUIRE(actual == expected);
}

TEST_CASE("skips mentions, flags, globs, other schemes and other hosts", "[media]") {
  const std::vector<Row> expected = {{"file:///work/app/ok.png", {"/work/app/ok.png"}}};
  REQUIRE(files("`@shot.png` `-o.mp4` `*.png` https://x.dev/a.png media:abc.png //host/a.png `gpu:/a.png` "
                "file:///work/app/ok.png") == expected);
}

TEST_CASE("names documents, and no text file", "[media]") {
  const std::vector<Row> expected = {
      {"report.pdf", {"/work/app/report.pdf"}},
      {"deck.pptx", {"/work/app/deck.pptx"}},
      {"out/q3.xlsx", {"/work/app/out/q3.xlsx"}},
  };
  REQUIRE(files("Wrote `report.pdf`, deck.pptx and [the sheet](out/q3.xlsx). Not `notes.md`, notes.txt or "
                "`src/app.ts`.") == expected);
}

TEST_CASE("reads Windows server paths in their own flavor", "[media]") {
  const std::vector<Row> expected = {{"C:\\proj\\out\\a.png", {"C:\\proj\\out\\a.png"}}};
  REQUIRE(files("`C:\\proj\\out\\a.png`", "C:\\proj") == expected);
}

TEST_CASE("leaves code blocks out", "[media]") {
  const std::string text = "Made `a.png`.\n" + fence() + "sh\nffmpeg -i in.mov out.mp4\n" + fence() + "\nAnd `b.png`.";
  const std::vector<Row> expected = {{"a.png", {"/work/app/a.png"}}, {"b.png", {"/work/app/b.png"}}};
  REQUIRE(files(text) == expected);
}

TEST_CASE("reads the mime type, or the name when the mime type is generic", "[media]") {
  REQUIRE(assetType("image/png") == std::optional<AssetType>(AssetType::image));
  REQUIRE(assetType("video/quicktime") == std::optional<AssetType>(AssetType::video));
  REQUIRE(assetType("audio/mpeg") == std::optional<AssetType>(AssetType::audio));
  REQUIRE_FALSE(assetType("text/plain", "a.png").has_value());
  REQUIRE(assetType("application/octet-stream", "a.mov") == std::optional<AssetType>(AssetType::video));
  REQUIRE(assetType("audio/ogg; codecs=opus") == std::optional<AssetType>(AssetType::audio));
  REQUIRE(assetType("", "IMG_0001.HEIC") == std::optional<AssetType>(AssetType::image));
  REQUIRE(assetType("", "take.mkv") == std::optional<AssetType>(AssetType::video));
  REQUIRE(assetType("", "memo.caf") == std::optional<AssetType>(AssetType::audio));
}

TEST_CASE("reads documents, and no text file, by mime type or name", "[media]") {
  const std::vector<std::pair<std::string, std::string>> documents = {
      {"a.pdf", "application/pdf"},
      {"a.doc", "application/msword"},
      {"a.docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"},
      {"a.xls", "application/vnd.ms-excel"},
      {"a.xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"},
      {"a.ppt", "application/vnd.ms-powerpoint"},
      {"a.pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation"},
      {"a.rtf", "application/rtf"},
      {"a.odt", "application/vnd.oasis.opendocument.text"},
      {"a.ods", "application/vnd.oasis.opendocument.spreadsheet"},
      {"a.odp", "application/vnd.oasis.opendocument.presentation"},
      {"a.epub", "application/epub+zip"},
      {"a.pages", "application/vnd.apple.pages"},
      {"a.numbers", "application/vnd.apple.numbers"},
      {"a.key", "application/vnd.apple.keynote"},
      {"a.zip", "application/zip"},
  };
  for (const auto &[name, mime] : documents) {
    std::string upper = name;
    for (char &c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    REQUIRE(assetMime(upper) == std::optional<std::string>(mime));
    REQUIRE(assetType(mime) == std::optional<AssetType>(AssetType::document));
    REQUIRE(assetType("application/octet-stream", name) == std::optional<AssetType>(AssetType::document));
  }
  for (const char *mime : {"application/x-iwork-pages-sffpages", "application/x-iwork-numbers-sffnumbers",
                           "application/x-iwork-keynote-sffkey", "application/x-iwork-keynote-sffkeynote"}) {
    REQUIRE(assetType(mime) == std::optional<AssetType>(AssetType::document));
  }
  REQUIRE(assetType("text/rtf") == std::optional<AssetType>(AssetType::document));
  REQUIRE(assetType("application/x-zip-compressed") == std::optional<AssetType>(AssetType::document));
  for (const char *name : {"a.md", "a.txt", "a.ts", "a.json", "a.html"}) {
    REQUIRE_FALSE(assetMime(name).has_value());
    REQUIRE_FALSE(assetType("", name).has_value());
  }
  REQUIRE_FALSE(assetType("text/markdown", "a.md").has_value());
  REQUIRE_FALSE(assetType("text/plain", "a.pdf").has_value());
  REQUIRE_FALSE(assetType("application/json").has_value());
}

TEST_CASE("tells paths on another host from the server's own", "[media]") {
  REQUIRE(networkPath("\\\\host\\share\\a.png"));
  REQUIRE(networkPath("//host/share/a.png"));
  REQUIRE(networkPath("\\\\?\\C:\\a.png"));
  REQUIRE_FALSE(networkPath("/work/a.png"));
  REQUIRE_FALSE(networkPath("C:\\work\\a.png"));
  REQUIRE_FALSE(networkPath("a.png"));
}
