#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "schema/tool_render.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::tool_render;

namespace {

filesystem::Entry entry(const std::string &path) { return filesystem::Entry{path, filesystem::EntryType::file}; }

filesystem::Match match(const std::string &path, int64_t line, std::string text,
                        std::vector<filesystem::Submatch> submatches = {}) {
  return filesystem::Match{entry(path), line, 0, std::move(text), std::move(submatches)};
}

}  // namespace

TEST_CASE("glob model content lists paths and notes truncation", "[tool-render]") {
  CHECK(globModelContent({}) == "No files found");
  CHECK(globModelContent({}, true) ==
        "No files found\n\n(Results are truncated: showing first 0 results. Consider using a more specific path or "
        "pattern.)");
  const std::vector<filesystem::Entry> entries = {entry("src/a.ts"), entry("src/b.ts")};
  CHECK(globModelContent(entries) == "src/a.ts\nsrc/b.ts");
  CHECK(globModelContent(entries, true) ==
        "src/a.ts\nsrc/b.ts\n\n(Results are truncated: showing first 2 results. Consider using a more specific path or "
        "pattern.)");
}

TEST_CASE("grep model content reports empty results and truncation", "[tool-render]") {
  CHECK(grepModelContent({}) == "No matches found");
  CHECK(grepModelContent({}, true) ==
        "No matches found\n\n(Results are truncated: showing first 0 results. Consider using a more specific path or "
        "pattern.)");
  const std::vector<filesystem::Match> matches = {match("a.txt", 3, "needle")};
  CHECK(grepModelContent(matches) == "Found 1 matches\na.txt:\n  Line 3: needle");
  CHECK(grepModelContent(matches, true) ==
        "Found 1 matches\na.txt:\n  Line 3: needle\n\n(Results are truncated: showing first 1 results. Consider using "
        "a more specific path or pattern.)");
}

TEST_CASE("grep model content groups consecutive matches by file", "[tool-render]") {
  const std::string longText(2001, 'x');
  const std::vector<filesystem::Match> matches = {
      match("a.txt", 1, "needle", {filesystem::Submatch{"needle", 0, 6}}),
      match("a.txt", 5, longText, {filesystem::Submatch{"x", 0, 1}, filesystem::Submatch{"x", 1, 2}}),
      match("b.txt", 9, "x"),
  };
  CHECK(grepModelContent(matches) == "Found 3 matches\na.txt:\n  Line 1: needle\n  Line 5 (2 matches, showing "
                                     "the first): " +
                                         longText + "\n\nb.txt:\n  Line 9: x");
}

TEST_CASE("grep model content notes hidden matches by UTF-16 length and submatch cap", "[tool-render]") {
  const std::string twoThousand(2000, 'x');
  const std::vector<filesystem::Submatch> two = {{"x", 0, 1}, {"x", 1, 2}};
  CHECK(grepModelContent({match("a", 1, twoThousand, two)}) ==
        "Found 1 matches\na:\n  Line 1: " + twoThousand);

  std::string emoji;
  for (int i = 0; i < 1001; ++i) emoji += "\xF0\x9F\x98\x80";
  CHECK(grepModelContent({match("a", 1, emoji, two)}) ==
        "Found 1 matches\na:\n  Line 1 (2 matches, showing the first): " + emoji);

  std::vector<filesystem::Submatch> hundred(100, filesystem::Submatch{"x", 0, 1});
  CHECK(grepModelContent({match("a", 1, std::string(2001, 'y'), hundred)}).find(
            "  Line 1 (100+ matches, showing the first): ") != std::string::npos);
  std::vector<filesystem::Submatch> ninetyNine(99, filesystem::Submatch{"x", 0, 1});
  CHECK(grepModelContent({match("a", 1, std::string(2001, 'y'), ninetyNine)}).find(
            "  Line 1 (99 matches, showing the first): ") != std::string::npos);
  CHECK(grepModelContent({match("a", 1, std::string(2001, 'y'), {filesystem::Submatch{"x", 0, 1}})}).find(
            "  Line 1: ") != std::string::npos);
}

TEST_CASE("grep model content stops at whole matches within the byte budget", "[tool-render]") {
  const std::string text = "..." + std::string(1000, 'y') + "Cloudflare" + std::string(990, 'y') + "...";
  REQUIRE(text.size() == 2006);
  const filesystem::Match one =
      match("generated.ts", 2, text, {filesystem::Submatch{"Cloudflare", 1003, 1013},
                                      filesystem::Submatch{"Cloudflare", 1003, 1013}});
  const std::vector<filesystem::Match> hundred(100, one);
  const GrepRendered rendered = grepRender(hundred);
  CHECK(rendered.truncated);
  CHECK(rendered.content.size() <= static_cast<std::size_t>(tool_output::MAX_BYTES));
  CHECK(rendered.content.find("  Line 2 (2 matches, showing the first): ..." + std::string(1000, 'y') +
                              "Cloudflare") != std::string::npos);
  CHECK(rendered.content.ends_with(
      "\n\n(Results are truncated: showing first 24 results. Consider using a more specific path or pattern.)"));

  const GrepRendered cut = grepRender({one}, true);
  CHECK(cut.truncated);
  CHECK(cut.content.ends_with(
      "\n\n(Results are truncated: showing first 1 results. Consider using a more specific path or pattern.)"));
  const GrepRendered uncut = grepRender({one}, false);
  CHECK_FALSE(uncut.truncated);
  CHECK(uncut.content == grepModelContent({one}, false));
}
