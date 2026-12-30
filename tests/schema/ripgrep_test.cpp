#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/ripgrep.hpp"
#include "util/base64.hpp"
#include "util/hash.hpp"
#include "util/js_text.hpp"
#include "util/media.hpp"

using namespace lazycode::schema::ripgrep;
using lazycode::Result;
using lazycode::schema::filesystem::EntryType;
using lazycode::schema::filesystem::Match;
using lazycode::util::media::PathFlavor;

namespace {

RawData bytesData(const std::string &bytes) {
  return RawData{true, lazycode::util::bytesToBase64(
                            std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t *>(bytes.data()),
                                                          bytes.size()))};
}

std::string repeated(std::string_view unit, size_t count) {
  std::string out;
  out.reserve(unit.size() * count);
  for (size_t index = 0; index < count; index++) out.append(unit);
  return out;
}

std::string matchJson(const std::string &line, int64_t lineNumber = 1, int64_t offset = 0,
                      size_t submatchCount = 1) {
  std::string submatches;
  for (size_t index = 0; index < submatchCount; index++) {
    if (index > 0) submatches += ",";
    submatches += R"({"match":{"text":"needle"},"start":0,"end":6})";
  }
  return R"({"type":"match","data":{"path":{"text":"./src\/match.ts"},"lines":{"text":")" + line +
         R"("},"line_number":)" + std::to_string(lineNumber) + R"(,"absolute_offset":)" + std::to_string(offset) +
         R"(,"submatches":[)" + submatches + R"(]}})";
}

}  // namespace

TEST_CASE("returns a bounded preview for matches on oversized lines", "[ripgrep]") {
  const RawData line1{false, "Cloudflare" + repeated("x", 70 * 1024) + "\n"};
  CHECK(preview(line1, 0) == "Cloudflare" + repeated("x", 1990) + "...");

  const std::string ys = repeated("y", 35 * 1024);
  const RawData line2{false, ys + "Cloudflare" + ys + "Cloudflare\n"};
  CHECK(preview(line2, 35 * 1024) == "..." + repeated("y", 1000) + "Cloudflare" + repeated("y", 990) + "...");

  const RawData line3{false, repeated("z", 35 * 1024) + "Cloudflare\n"};
  CHECK(preview(line3, 35 * 1024) == "..." + repeated("z", 1989) + "Cloudflare\n");
}

TEST_CASE("cuts oversized line previews on whole characters", "[ripgrep]") {
  const RawData line1{false, repeated("x", 1999) + "\U0001F600" + repeated("x", 999) + "tail" +
                                 repeated("x", 2000) + "\n"};
  CHECK(preview(line1, 1999 + 4 + 999) == "..." + repeated("x", 999) + "tail" + repeated("x", 997) + "...");

  const RawData line2{false, repeated("x", 2000) + "tail" + repeated("x", 995) + "\U0001F600" +
                                 repeated("x", 2000) + "\n"};
  CHECK(preview(line2, 2000) == "..." + repeated("x", 1000) + "tail" + repeated("x", 995) + "...");

  // Short lines are returned unchanged.
  CHECK(preview(RawData{false, "short line\n"}, 6) == "short line\n");
}

TEST_CASE("greps lines that are not valid UTF-8", "[ripgrep]") {
  const std::string latin1 = "needle caf\xe9\n";
  const std::string json = R"({"type":"match","data":{"path":{"text":"latin1.txt"},"lines":{)" +
                           std::string(R"("bytes":")") + lazycode::util::bytesToBase64(
                               std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t *>(latin1.data()),
                                                             latin1.size())) +
                           R"("},"line_number":1,"absolute_offset":0,"submatches":[{"match":{"text":"needle"},"start":0,"end":6}]}})";
  const auto parsed = parseGrepLine(json, PathFlavor(false));
  REQUIRE(parsed);
  REQUIRE(parsed.value().has_value());
  const Match &match = *parsed.value();
  CHECK(match.entry.path == "latin1.txt");
  CHECK(match.entry.type == EntryType::file);
  CHECK(match.line == 1);
  CHECK(match.offset == 0);
  CHECK(match.text == "needle caf\xEF\xBF\xBD\n");
  REQUIRE(match.submatches.size() == 1);
  CHECK(match.submatches[0].text == "needle");
  CHECK(match.submatches[0].start == 0);
  CHECK(match.submatches[0].end == 6);

  // A long non-UTF-8 line is bounded by the decoded prefix before the match.
  const std::string oversized = repeated("x", 1999) + "tail" + repeated("x", 3000) + "\n";
  const RawData encoded = bytesData(oversized);
  // The byte offset of tail equals its character offset for the ASCII prefix.
  CHECK(preview(encoded, 1999) == "..." + repeated("x", 1000) + "tail" + repeated("x", 996) + "...");
}

TEST_CASE("parses ripgrep JSON match rows and bounds submatches", "[ripgrep]") {
  const auto parsed = parseGrepLine(matchJson("needle\\n", 7, 120), PathFlavor(false));
  REQUIRE(parsed);
  REQUIRE(parsed.value().has_value());
  const Match &match = *parsed.value();
  CHECK(match.entry.path == "src/match.ts");
  CHECK(match.line == 7);
  CHECK(match.offset == 120);
  CHECK(match.text == "needle\n");
  REQUIRE(match.submatches.size() == 1);
  CHECK(match.submatches[0].text == "needle");

  const auto truncated = parseGrepLine(matchJson("needle\\n", 1, 0, 101), PathFlavor(false));
  REQUIRE(truncated);
  REQUIRE(truncated.value().has_value());
  CHECK(truncated.value()->submatches.size() == MAX_SUBMATCHES);

  const auto nonMatch = parseGrepLine(R"({"type":"begin","data":{"path":{"text":"x"}}})", PathFlavor(false));
  REQUIRE(nonMatch);
  CHECK_FALSE(nonMatch.value().has_value());
  const auto scalar = parseGrepLine("42", PathFlavor(false));
  REQUIRE(scalar);
  CHECK_FALSE(scalar.value().has_value());

  const auto invalidJson = parseGrepLine("{not json", PathFlavor(false));
  REQUIRE_FALSE(invalidJson);
  CHECK(invalidJson.error().message == "Invalid ripgrep JSON output");

  const auto invalidMatch = parseGrepLine(R"({"type":"match","data":{"path":{"text":"x"}}})", PathFlavor(false));
  REQUIRE_FALSE(invalidMatch);
  CHECK(invalidMatch.error().message == "Invalid ripgrep match output");
}

TEST_CASE("normalizes ripgrep result paths per environment separator", "[ripgrep]") {
  const PathFlavor posix(false);
  CHECK(normalizePath("././src/foo.ts", posix) == "src/foo.ts");
  CHECK(normalizePath("///abs/path", posix) == "abs/path");
  CHECK(normalizePath(".//leading", posix) == "leading");
  CHECK(normalizePath("\\actual\\name.txt", posix) == "\\actual\\name.txt");
  CHECK(normalizePath(".", posix) == ".");

  const PathFlavor windows(true);
  CHECK(normalizePath(".\\src\\foo.ts", windows) == "src/foo.ts");
  CHECK(normalizePath("\\\\server\\share\\file", windows) == "server/share/file");
  CHECK(normalizePath("./sub/file", windows) == "sub/file");
}

TEST_CASE("classifies ripgrep pattern, glob and process failures", "[ripgrep]") {
  CHECK(isInvalidPattern("regex parse error"));
  CHECK(isInvalidPattern("error parsing regex near ..."));
  CHECK(isInvalidPattern("literal newline is not allowed in a regex"));
  CHECK(isInvalidPattern("compiled regex exceeds size limit"));
  CHECK_FALSE(isInvalidPattern("no such file"));

  CHECK_FALSE(classifyFailure(0, "warn").has_value());
  CHECK_FALSE(classifyFailure(1, "nothing found").has_value());
  CHECK_FALSE(classifyFailure(2, "some partial diagnostic").has_value());

  const auto glob = classifyFailure(2, "rg: error parsing glob [z-a]\n", "*.ts");
  REQUIRE(glob.has_value());
  const auto *globError = std::get_if<InvalidGlobError>(&*glob);
  REQUIRE(globError != nullptr);
  CHECK(globError->message == "[z-a]");

  const auto glob13 = classifyFailure(2, "error parsing glob *.ts  \n");
  REQUIRE(glob13.has_value());
  CHECK(std::get<InvalidGlobError>(*glob13).message == "*.ts");

  const auto pattern = classifyFailure(2, "regex parse error:\n  (\n", "(");
  REQUIRE(pattern.has_value());
  const auto *patternError = std::get_if<InvalidPatternError>(&*pattern);
  REQUIRE(patternError != nullptr);
  CHECK(patternError->pattern == "(");
  CHECK(patternError->message == "regex parse error:\n  (");

  const auto failed = classifyFailure(3, "  boom\n");
  REQUIRE(failed.has_value());
  CHECK(std::get<Error>(*failed).message == "boom");
  const auto blank = classifyFailure(3, " \n");
  REQUIRE(blank.has_value());
  CHECK(std::get<Error>(*blank).message == "ripgrep failed with code 3");
}

TEST_CASE("builds ripgrep glob, find and grep arguments", "[ripgrep]") {
  CHECK(globArgs(GlobArgsInput{"**/*.ts"}) ==
        std::vector<std::string>{"--no-config", "--files", "--glob=**/*.ts", "--glob=!**/.*", "--glob=!**/.git/**",
                                 "."});
  CHECK(globArgs(GlobArgsInput{"**/*.ts", true, true}) ==
        std::vector<std::string>{"--no-config", "--files", "--hidden", "--follow", "--glob=**/*.ts",
                                 "--glob=!**/.git/**", "."});

  CHECK(findArgs(FindArgsInput{"*"}) ==
        std::vector<std::string>{"--no-config", "--files", "--glob=!**/.git/**", "."});
  CHECK(findArgs(FindArgsInput{"*.ts", {"Pictures/**", "vendor/**"}, true, false}) ==
        std::vector<std::string>{"--no-config", "--files", "--hidden", "--glob=*.ts", "--glob=!Pictures/**",
                                 "--glob=!vendor/**", "--glob=!**/.git/**", "."});

  GrepArgsInput grep;
  grep.pattern = "needle";
  CHECK(grepArgs(grep) == std::vector<std::string>{"--no-config", "--json", "--hidden", "--no-messages",
                                                   "--glob=!**/.git/**", "--", "needle", "."});
  grep.literal = true;
  grep.caseSensitive = false;
  grep.include = "*.ts";
  grep.file = "src";
  CHECK(grepArgs(grep) == std::vector<std::string>{"--no-config", "--json", "--hidden", "--no-messages",
                                                   "--fixed-strings", "--ignore-case", "--glob=*.ts",
                                                   "--glob=!**/.git/**", "--", "needle", "src"});
}

TEST_CASE("accepts a download matching the pinned hash", "[ripgrep]") {
  const std::string archive = "ripgrep archive";
  const std::vector<std::uint8_t> bytes(archive.begin(), archive.end());
  const std::string hash = lazycode::util::hash::sha256(archive);
  CHECK_NOTHROW(verifyDownload(bytes, "ripgrep.tar.gz", hash));
}

TEST_CASE("refuses a download whose hash does not match", "[ripgrep]") {
  const std::string archive = "ripgrep archive";
  const std::vector<std::uint8_t> bytes(archive.begin(), archive.end());
  const std::string actual = lazycode::util::hash::sha256(archive);
  const std::string expected(64, '0');
  try {
    verifyDownload(bytes, "ripgrep.tar.gz", expected);
    FAIL("expected verifyDownload to throw");
  } catch (const std::runtime_error &error) {
    CHECK(std::string(error.what()) == "ripgrep download ripgrep.tar.gz failed SHA-256 verification: expected " +
                                           expected + ", got " + actual);
  }
}
