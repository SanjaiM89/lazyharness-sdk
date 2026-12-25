#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <regex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "schema/tool_output.hpp"

using namespace lazycode::schema;
namespace fs = std::filesystem;
namespace to = lazycode::schema::tool_output;
namespace tool = lazycode::schema::tool;

namespace {

struct TempDir {
  fs::path path;

  TempDir() {
    std::string pattern = (fs::temp_directory_path() / "lazycode-tool-output-XXXXXX").string();
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    const char *created = ::mkdtemp(buffer.data());
    REQUIRE(created != nullptr);
    path = created;
  }
  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;
  ~TempDir() {
    std::error_code error;
    fs::remove_all(path, error);
  }
};

void configure(to::Service &service, std::optional<std::int64_t> maxLines,
               std::optional<std::int64_t> maxBytes) {
  service.transform([maxLines, maxBytes](to::Editor &editor) {
    editor.configure(to::LimitsUpdate{maxLines, maxBytes});
  });
}

struct Store {
  TempDir tmp;
  to::Service output;

  explicit Store(std::optional<std::pair<std::int64_t, std::int64_t>> limits = std::nullopt)
      : output(tmp.path.string()) {
    if (limits) configure(output, limits->first, limits->second);
  }
};

std::optional<std::pair<std::int64_t, std::int64_t>> limits(std::int64_t maxLines, std::int64_t maxBytes) {
  return std::pair<std::int64_t, std::int64_t>{maxLines, maxBytes};
}

std::string joinLines(const std::vector<std::string> &lines, std::size_t from, std::size_t to,
                      const std::string &separator = "\n") {
  std::string out;
  for (std::size_t index = from; index < to; ++index) {
    if (index != from) out += separator;
    out += lines[index];
  }
  return out;
}

std::string repeat(const std::string &unit, std::size_t count) {
  std::string out;
  out.reserve(unit.size() * count);
  for (std::size_t index = 0; index < count; ++index) out += unit;
  return out;
}

to::Result textResult(std::string text) {
  return to::Result{std::nullopt, {tool::TextContent{std::move(text)}}, std::nullopt};
}

std::string shownText(const to::Result &result) { return to::textOf(result.content); }

std::string outputPath(const to::Result &result) {
  REQUIRE(result.metadata.has_value());
  const auto found = result.metadata->find("outputPath");
  REQUIRE(found != result.metadata->end());
  REQUIRE(found->second.is_string());
  return found->second.get<std::string>();
}

std::string readAll(const std::string &path) {
  std::ifstream input(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

bool pathExists(const fs::path &path) {
  std::error_code error;
  return fs::exists(path, error) && !error;
}

bool wellFormed(const std::string &text) {
  std::size_t index = 0;
  while (index < text.size()) {
    const auto lead = static_cast<unsigned char>(text[index]);
    if (lead < 0x80) {
      ++index;
      continue;
    }
    std::size_t width = 0;
    std::uint32_t value = 0;
    std::uint32_t minimum = 0;
    if (lead >= 0xc2 && lead <= 0xdf) {
      width = 2;
      value = lead & 0x1f;
      minimum = 0x80;
    } else if (lead >= 0xe0 && lead <= 0xef) {
      width = 3;
      value = lead & 0x0f;
      minimum = 0x800;
    } else if (lead >= 0xf0 && lead <= 0xf4) {
      width = 4;
      value = lead & 0x07;
      minimum = 0x10000;
    } else {
      return false;
    }
    if (index + width > text.size()) return false;
    for (std::size_t offset = 1; offset < width; ++offset) {
      const auto byte = static_cast<unsigned char>(text[index + offset]);
      if ((byte & 0xc0) != 0x80) return false;
      value = (value << 6) | (byte & 0x3f);
    }
    if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) return false;
    index += width;
  }
  return true;
}

}  // namespace

TEST_CASE("keeps start and end lines around one cut marker and saves the full output", "[tool-output]") {
  Store store(limits(10, 100'000));
  auto &service = store.output;
  Json output = Json{{"items", Json::array({1, 2, 3})}};
  std::vector<std::string> lines;
  for (int index = 1; index <= 100; ++index) lines.push_back("line " + std::to_string(index));
  const std::string full = joinLines(lines, 0, lines.size());
  const to::Result result =
      service.truncate(to::Result{output, {tool::TextContent{full}}, std::nullopt});

  REQUIRE(result.output.has_value());
  CHECK(*result.output == output);
  const std::string path = outputPath(result);
  REQUIRE(result.metadata.has_value());
  CHECK(*result.metadata == tool::Metadata{{"truncated", true}, {"outputPath", path}});
  CHECK(readAll(path) == full);
  const std::size_t cut = (joinLines(lines, 5, 95) + "\n").size();
  CHECK(cut == 716);
  const std::string expected = joinLines(lines, 0, 5) + "\n\n[lines 6-95 of 100 cut (" +
                               std::to_string(cut) + " bytes); full output saved to " + path + "]\n\n" +
                               joinLines(lines, 95, lines.size());
  CHECK(shownText(result) == expected);
}

TEST_CASE("keeps the preview when the full output cannot be saved", "[tool-output]") {
  Store store(limits(4, 1'000));
  auto &service = store.output;
  {
    std::ofstream blocking(fs::path(store.tmp.path) / to::DIRECTORY);
    REQUIRE(blocking.good());
    blocking << "not a directory";
  }
  std::vector<std::string> lines;
  for (int index = 1; index <= 10; ++index) lines.push_back("line " + std::to_string(index));
  const to::Result result =
      service.truncate(to::Result{std::nullopt, {tool::TextContent{joinLines(lines, 0, lines.size())}},
                                  std::nullopt});
  REQUIRE(result.metadata.has_value());
  CHECK(*result.metadata == tool::Metadata{{"truncated", true}});
  const std::string shown = shownText(result);
  const std::regex pattern(
      R"(^line 1\nline 2\n\n\[lines 3-8 of 10 cut \(\d+ bytes\); full output could not be saved: E[A-Z]+: [^\n]+\]\n\nline 9\nline 10$)",
      std::regex::ECMAScript);
  CHECK(std::regex_match(shown, pattern));
}

TEST_CASE("cuts a single long line on UTF-8 character boundaries", "[tool-output]") {
  Store store(limits(100, 1'000));
  auto &service = store.output;

  const to::Result longResult = service.truncate(textResult(repeat("a", 3'000) + repeat("b", 3'000)));
  CHECK(shownText(longResult) == repeat("a", 500) +
                                      "\n\n[part of line 1 of 1 cut (5 KB); full output saved to " +
                                      outputPath(longResult) + "]\n\n" + repeat("b", 500));

  const to::Result checks = service.truncate(textResult(repeat("\xE2\x9C\x93", 1'000)));
  CHECK(shownText(checks) ==
        repeat("\xE2\x9C\x93", 166) + "\n\n[part of line 1 of 1 cut (2 KB); full output saved to " +
            outputPath(checks) + "]\n\n" + repeat("\xE2\x9C\x93", 166));

  const to::Result emoji = service.truncate(textResult(repeat("\xF0\x9F\x98\x80", 1'000)));
  const std::string emojiShown = shownText(emoji);
  CHECK(emojiShown ==
        repeat("\xF0\x9F\x98\x80", 125) + "\n\n[part of line 1 of 1 cut (3 KB); full output saved to " +
            outputPath(emoji) + "]\n\n" + repeat("\xF0\x9F\x98\x80", 125));
  CHECK(wellFormed(emojiShown));
}

TEST_CASE("keeps start and end of single-line JSON longer than the byte limit", "[tool-output]") {
  Store store(limits(100, 1'000));
  auto &service = store.output;
  Json items = Json::array();
  for (int index = 0; index < 500; ++index) items.push_back(index);
  const std::string text = Json{{"items", items}, {"ok", true}}.dump();
  const to::Result result = service.truncate(textResult(text));
  const std::string shown = shownText(result);
  CHECK(shown.starts_with(text.substr(0, 500) + "\n\n[part of line 1 of 1 cut ("));
  CHECK(shown.ends_with("\n\n" + text.substr(text.size() - 500)));
  CHECK(shown.ends_with(",\"ok\":true}"));
}

TEST_CASE("snaps to whole lines around a long line when they fill over half of each side", "[tool-output]") {
  Store store(limits(100, 1'000));
  auto &service = store.output;
  const std::string text = repeat("a", 300) + "\n" + repeat("x", 5'000) + "\n" + repeat("b", 300);
  const to::Result result = service.truncate(textResult(text));
  CHECK(shownText(result) == repeat("a", 300) +
                                  "\n\n[line 2 of 3 cut (5 KB); full output saved to " +
                                  outputPath(result) + "]\n\n" + repeat("b", 300));
}

TEST_CASE("handles very small line and byte limits cleanly", "[tool-output]") {
  Store store;
  auto &service = store.output;

  configure(service, 0, 1'000);
  const to::Result zero = service.truncate(textResult("secret"));
  CHECK(shownText(zero) == "[line 1 of 1 cut (6 bytes); full output saved to " + outputPath(zero) + "]");

  configure(service, 1, 1'000);
  const to::Result one = service.truncate(textResult("one\ntwo\nthree"));
  CHECK(shownText(one) == "one\n\n[lines 2-3 of 3 cut (9 bytes); full output saved to " +
                              outputPath(one) + "]");

  configure(service, 2, 1'000);
  const to::Result two = service.truncate(textResult("one\ntwo\nthree"));
  CHECK(shownText(two) == "one\n\n[line 2 of 3 cut (4 bytes); full output saved to " + outputPath(two) +
                              "]\n\nthree");

  configure(service, 100, 20);
  const to::Result tiny = service.truncate(textResult(repeat("a", 200)));
  CHECK(shownText(tiny) == repeat("a", 10) + "\n\n[part of line 1 of 1 cut (180 bytes); full output saved to " +
                              outputPath(tiny) + "]\n\n" + repeat("a", 10));

  configure(service, 100, 0);
  const to::Result zeroBytes = service.truncate(textResult("secret"));
  CHECK(shownText(zeroBytes) ==
        "[line 1 of 1 cut (6 bytes); full output saved to " + outputPath(zeroBytes) + "]");
}

TEST_CASE("handles CRLF, blank lines and trailing newlines accurately", "[tool-output]") {
  Store store(limits(2, 1'000));
  auto &service = store.output;

  const to::Result crlf = service.truncate(textResult("one\r\ntwo\r\nthree\r\nfour"));
  CHECK(shownText(crlf) == "one\n\n[lines 2-3 of 4 cut (12 bytes); full output saved to " + outputPath(crlf) +
                               "]\n\nfour");

  const to::Result blank = service.truncate(textResult("a\n\n\nb"));
  CHECK(shownText(blank) == "a\n\n[lines 2-3 of 4 cut (2 bytes); full output saved to " + outputPath(blank) +
                                "]\n\nb");

  const to::Result trailing = service.truncate(textResult("one\ntwo\nthree\nfour\n"));
  CHECK(shownText(trailing) == "one\n\n[lines 2-3 of 4 cut (10 bytes); full output saved to " +
                                   outputPath(trailing) + "]\n\nfour");
}

TEST_CASE("joins text parts with a line break only where one is missing and keeps files in place",
          "[tool-output]") {
  Store store(limits(4, 100'000));
  auto &service = store.output;
  const tool::FileContent file{"file:///image.png", "image/png", std::nullopt};
  const tool::Content filePart = file;
  const to::Result result = service.truncate(to::Result{
      std::nullopt,
      {tool::TextContent{"one\ntwo"}, filePart, tool::TextContent{"three\nfour\nfive"}},
      std::nullopt});
  const std::string path = outputPath(result);
  CHECK(readAll(path) == "one\ntwo\nthree\nfour\nfive");
  REQUIRE(result.content.size() == 2);
  REQUIRE(std::holds_alternative<tool::TextContent>(result.content[0]));
  CHECK(std::get<tool::TextContent>(result.content[0]).text ==
        "one\ntwo\n\n[line 3 of 5 cut (6 bytes); full output saved to " + path + "]\n\nfour\nfive");
  CHECK(result.content[1] == filePart);

  const to::Result alreadyBroken = service.truncate(to::Result{
      std::nullopt,
      {tool::TextContent{"one\n"}, tool::TextContent{"two"}, tool::TextContent{"three"},
       tool::TextContent{"four"}, tool::TextContent{"five"}},
      std::nullopt});
  CHECK(readAll(outputPath(alreadyBroken)) == "one\ntwo\nthree\nfour\nfive");
}

TEST_CASE("skips results that report a truncation state", "[tool-output]") {
  Store store;
  auto &service = store.output;
  const std::vector<tool::Content> content = {tool::TextContent{"one\ntwo"}};
  const to::Result truncated{std::nullopt, content,
                             tool::Metadata{{"truncated", true}, {"source", "tool"}}};
  const to::Result retained{std::nullopt, content,
                            tool::Metadata{{"truncated", false}, {"source", "tool"}}};
  CHECK(service.truncate(truncated) == truncated);
  CHECK(service.truncate(retained) == retained);
}

TEST_CASE("marks results that fit without changing their content", "[tool-output]") {
  Store store;
  auto &service = store.output;
  const std::vector<tool::Content> content = {tool::TextContent{"small"}};
  const to::Result result = service.truncate(to::Result{std::nullopt, content, std::nullopt});
  CHECK(result == to::Result{std::nullopt, content, tool::Metadata{{"truncated", false}}});
}

TEST_CASE("does not count a trailing newline as another line", "[tool-output]") {
  Store store(limits(2, 1'000));
  auto &service = store.output;
  const std::vector<tool::Content> content = {tool::TextContent{"one\ntwo\n"}};
  const to::Result result = service.truncate(to::Result{std::nullopt, content, std::nullopt});
  CHECK(result == to::Result{std::nullopt, content, tool::Metadata{{"truncated", false}}});
}

TEST_CASE("uses file modification time when IDs wrap", "[tool-output]") {
  Store store;
  auto &service = store.output;
  const fs::path directory = store.tmp.path / to::DIRECTORY;
  const fs::path old = directory / to::fileName((1LL << 36) - 1);
  const fs::path recent = directory / to::fileName((1LL << 36) + 1);
  fs::create_directories(directory);
  {
    std::ofstream oldFile(old);
    REQUIRE(oldFile.good());
    oldFile << "old";
  }
  {
    std::ofstream recentFile(recent);
    REQUIRE(recentFile.good());
    recentFile << "recent";
  }
  fs::last_write_time(old, fs::file_time_type::clock::now() - std::chrono::hours(8 * 24));
  service.cleanup();
  CHECK_FALSE(pathExists(old));
  CHECK(pathExists(recent));
}

TEST_CASE("keepEnds without maxLines ignores the line limit and cuts on byte boundaries",
          "[tool-output]") {
  std::vector<std::string> lines;
  for (int index = 1; index <= 5'000; ++index) {
    std::string number = std::to_string(index);
    while (number.size() < 4) number.insert(number.begin(), '0');
    lines.push_back("l" + number);
  }
  const std::string full = joinLines(lines, 0, lines.size()) + "\n";
  const std::vector<std::uint8_t> bytes(full.begin(), full.end());
  const std::int64_t maxBytes = 13'200;
  const std::int64_t tailFrom = static_cast<std::int64_t>(full.size()) - maxBytes / 2 - 3;
  const to::Ends ends = to::keepEnds(
      std::span<const std::uint8_t>(bytes.data(), static_cast<std::size_t>(maxBytes / 2 + 3)),
      std::span<const std::uint8_t>(bytes.data() + tailFrom, bytes.size() - static_cast<std::size_t>(tailFrom)),
      tailFrom, static_cast<std::int64_t>(full.size()), maxBytes, std::nullopt);
  CHECK(to::newlinesIn(ends.start) == 1'100);
  CHECK(to::newlinesIn(ends.end) == 1'100);
  CHECK_FALSE(ends.endCutsLine);
}

TEST_CASE("only keeps the hourly cleanup timer armed while retained files exist", "[tool-output]") {
  Store store;
  auto &service = store.output;
  CHECK_FALSE(service.sweeper().sleeping());
  CHECK(service.sweeper().pendingSleeps() == 0);
  CHECK(service.sweeper().totalSleeps() == 0);

  const to::Bytes bytes = {0x68, 0x65, 0x6c, 0x6c, 0x6f};
  const std::string file = service.save(bytes, ".txt");
  CHECK(readAll(file) == "hello");
  CHECK(service.sweeper().pendingSleeps() == 1);

  fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::hours(8 * 24));
  service.sweeper().advance(to::Sweeper::HOUR_MS);
  CHECK_FALSE(pathExists(file));
  CHECK(service.sweeper().pendingSleeps() == 0);
  CHECK_FALSE(service.sweeper().sleeping());
  CHECK(service.sweeper().waiting());

  const std::int64_t before = service.sweeper().totalSleeps();
  service.sweeper().advance(3 * to::Sweeper::HOUR_MS);
  CHECK(service.sweeper().pendingSleeps() == 0);
  CHECK(service.sweeper().totalSleeps() == before);
}

TEST_CASE("formats byte sizes and notes without a known line count", "[tool-output]") {
  CHECK(to::formatSize(0) == "0 bytes");
  CHECK(to::formatSize(1) == "1 byte");
  CHECK(to::formatSize(2) == "2 bytes");
  CHECK(to::formatSize(1'023) == "1023 bytes");
  CHECK(to::formatSize(1'024) == "1 KB");
  CHECK(to::formatSize(1'500) == "1 KB");
  CHECK(to::formatSize(1'536) == "2 KB");
  CHECK(to::formatSize(2'560) == "3 KB");
  CHECK(to::formatSize(50 * 1'024) == "50 KB");
  CHECK(to::formatSize(1'024 * 1'024) == "1024 KB");
  CHECK(to::formatSize(1'024 * 1'024 + 1) == "1.0 MB");
  CHECK(to::formatSize(1'024 * 1'536) == "1.5 MB");

  to::Ends ends;
  ends.start = {'a'};
  ends.end = {'b'};
  ends.cut = 2'048;
  CHECK(to::cutNote(ends, std::nullopt, "saved to file") == "[2 KB cut; saved to file]");
}

TEST_CASE("creates unscoped ascending file names with a tool prefix", "[tool-output]") {
  const std::string plain = to::fileName();
  CHECK(plain.starts_with("tool_"));
  CHECK(plain.size() == 31);
  const std::regex pattern(R"(^tool_[0-9a-f]{12}[0-9A-Za-z]{14}$)");
  CHECK(std::regex_match(plain, pattern));
  const std::string small = to::fileName((1LL << 36) - 1);
  const std::string large = to::fileName((1LL << 36) + 1);
  CHECK(std::regex_match(small, pattern));
  CHECK(std::regex_match(large, pattern));
  CHECK(small != large);
  CHECK(small.substr(0, 17) == "tool_fffffffff001");
  CHECK(large.substr(0, 17) == "tool_000000001001");
}

TEST_CASE("finds UTF-8 characters crossing a cut and running prefixes", "[tool-output]") {
  const to::Bytes check = {0xe2, 0x9c, 0x93};
  CHECK(to::splitCharacter(check, 1, false) == to::Split{0, 3});
  CHECK(to::splitCharacter(check, 2, false) == to::Split{0, 3});
  CHECK_FALSE(to::splitCharacter(check, 3, false).has_value());
  CHECK_FALSE(to::splitCharacter(check, 0, false).has_value());

  const to::Bytes prefix = {0xe2};
  CHECK(to::splitCharacter(prefix, 1, true) == to::Split{0, std::nullopt});
  CHECK_FALSE(to::splitCharacter(prefix, 1, false).has_value());

  const to::Bytes bad = {0xe2, 0x28, 0xa1};
  CHECK_FALSE(to::splitCharacter(bad, 1, false).has_value());
  const to::Bytes badPrefix = {0xe2, 0x28};
  CHECK_FALSE(to::splitCharacter(badPrefix, 1, true).has_value());

  const to::Bytes continuation = {0x80, 0x80, 0x80};
  CHECK_FALSE(to::splitCharacter(continuation, 2, false).has_value());
  const to::Bytes invalidLead = {0xc0, 0x80};
  CHECK_FALSE(to::splitCharacter(invalidLead, 1, false).has_value());
}

TEST_CASE("joins only text parts with line breaks and truncates through the service", "[tool-output]") {
  const tool::Content file = tool::FileContent{"file:///a.txt", "text/plain", std::nullopt};
  CHECK(to::textOf({}) == "");
  CHECK(to::textOf({file}) == "");
  CHECK(to::textOf({tool::TextContent{"a"}, file, tool::TextContent{"b"}}) == "a\nb");
  CHECK(to::textOf({tool::TextContent{""}, tool::TextContent{"x"}}) == "\nx");

  Store store(limits(1, 1'000));
  CHECK(to::truncateText(store.output, "small") == "small");
  const std::string bounded = to::truncateText(store.output, "one\ntwo");
  CHECK(bounded.starts_with("one\n\n["));
  CHECK(bounded.ends_with("]"));
}
