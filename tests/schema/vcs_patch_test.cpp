#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "schema/vcs_patch.hpp"

using namespace lazycode::schema::vcs_patch;

namespace {

const std::string kHeader =
    "Index: a.txt\n"
    "===================================================================\n"
    "--- a.txt\n"
    "+++ a.txt\n";

}  // namespace

TEST_CASE("vcs patch builders emit zero-context jsdiff formatted patches", "[vcs-patch]") {
  CHECK(PATCH_CONTEXT_LINES == 1'000'000);
  CHECK(MAX_PATCH_BYTES == 10'000'000);
  CHECK(MAX_TOTAL_PATCH_BYTES == 10'000'000);

  CHECK(emptyPatch("a.txt") == kHeader);
  CHECK(emptyPatch("a.txt") == emptyPatch("a.txt"));
  CHECK(addPatch("a.txt", "") == kHeader);
  CHECK(deletePatch("a.txt", "") == kHeader);
  CHECK(addPatch("a.txt", "one\ntwo\n") ==
        kHeader + "@@ -0,0 +1,2 @@\n+one\n+two\n");
  CHECK(deletePatch("a.txt", "one\ntwo\n") ==
        kHeader + "@@ -1,2 +0,0 @@\n-one\n-two\n");
  CHECK(addPatch("a.txt", "solo") ==
        kHeader + "@@ -0,0 +1,1 @@\n+solo\n\\ No newline at end of file\n");
  CHECK(deletePatch("a.txt", "solo") ==
        kHeader + "@@ -1,1 +0,0 @@\n-solo\n\\ No newline at end of file\n");
}

TEST_CASE("vcs patch counts changed lines but ignores diff file headers", "[vcs-patch]") {
  const std::string diff =
      "--- a/one.txt\n"
      "+++ b/one.txt\n"
      "@@ -1,2 +1,2 @@\n"
      "-old\n"
      "+++not a header? no, starts with +++\n"
      "+new\n"
      " context\n"
      "--- also header-like\n"
      "---real deletion\n";
  const Count counts = countPatch(diff);
  // "+++" and "---" lines are ignored; the "+++not..." line also starts
  // with "+++" so it is ignored per upstream startsWith("+++") check.
  CHECK(counts.additions == 1);
  CHECK(counts.deletions == 1);

  CHECK(countPatch("") == Count{});
  CHECK(countPatch("+++\n---\n") == Count{});
  CHECK(countPatch("+a\n+b\n-c") == Count{2, 1});
}

TEST_CASE("vcs patch parses quoted paths and path tokens", "[vcs-patch]") {
  std::size_t end = 0;
  auto quoted = parseQuotedPath("\"a\\tb\\nc\\rd\\\"e\\\\f\" rest", &end);
  REQUIRE(quoted.has_value());
  CHECK(*quoted == "a\tb\nc\rd\"e\\f");
  CHECK(end == 18);
  CHECK_FALSE(parseQuotedPath("\"unterminated").has_value());
  // Unknown escape characters drop the backslash.
  CHECK(parseQuotedPath("\"x\\qy\"") == std::optional<std::string>("xqy"));
  CHECK(parsePathToken("\"quoted name\"\textra") == "quoted name");
  CHECK(parsePathToken("\"quoted\\tname\"\tignored") == "quoted\tname");
  CHECK(parsePathToken("plain\tignored") == "plain");
  CHECK(parsePathToken("\"unterminated") == "\"unterminated");
}

TEST_CASE("vcs patch derives files from diff paths, git headers and chunks", "[vcs-patch]") {
  CHECK_FALSE(fileFromDiffPath(std::nullopt).has_value());
  CHECK_FALSE(fileFromDiffPath("").has_value());
  CHECK_FALSE(fileFromDiffPath("/dev/null").has_value());
  CHECK(fileFromDiffPath("a/src/main.cpp") == std::optional<std::string>("src/main.cpp"));
  CHECK(fileFromDiffPath("b/src/main.cpp") == std::optional<std::string>("src/main.cpp"));
  CHECK(fileFromDiffPath("src/main.cpp") == std::optional<std::string>("src/main.cpp"));
  CHECK(fileFromDiffPath("\"b/quoted\\tname\"") == std::optional<std::string>("quoted\tname"));
  CHECK(fileFromDiffPath("b/name with space\t2024") == std::optional<std::string>("name with space"));

  CHECK(fileFromGitHeader("a/one b/two") == std::optional<std::string>("two"));
  CHECK(fileFromGitHeader("\"a/one two\" b/two three") == std::optional<std::string>("two three"));
  CHECK(fileFromGitHeader("\"a/one two\" \"b/three four\"") == std::optional<std::string>("three four"));
  CHECK_FALSE(fileFromGitHeader("a/one").has_value());
  CHECK_FALSE(fileFromGitHeader("").has_value());
  CHECK_FALSE(fileFromGitHeader("\"a/one\"   ").has_value());

  const std::string chunk =
      "diff --git a/src/a b/src/a\n"
      "--- a/src/a\n"
      "+++ b/src/a\n"
      "@@ -1 +1 @@\n"
      "-x\n"
      "+y\n";
  CHECK(fileFromPatchChunk(chunk) == std::optional<std::string>("src/a"));

  const std::string added = "diff --git a/new b/new\n--- /dev/null\n+++ b/new\n@@ -0,0 +1 @@\n+x\n";
  CHECK(fileFromPatchChunk(added) == std::optional<std::string>("new"));

  const std::string deleted = "diff --git a/gone b/gone\n--- a/gone\n+++ /dev/null\n@@ -1 +0,0 @@\n-x\n";
  CHECK(fileFromPatchChunk(deleted) == std::optional<std::string>("gone"));

  const std::string headerOnly = "diff --git a/only b/only\nbinary\n";
  CHECK(fileFromPatchChunk(headerOnly) == std::optional<std::string>("only"));

  const std::string quotedOnly = "diff --git \"a/with space\" \"b/with space\"\nbinary\n";
  CHECK(fileFromPatchChunk(quotedOnly) == std::optional<std::string>("with space"));

  const std::string noFile = "diff --git broken\n";
  CHECK_FALSE(fileFromPatchChunk(noFile).has_value());
  CHECK_FALSE(fileFromPatchChunk("").has_value());
}

TEST_CASE("vcs patch splits git patches and drops trailing partial chunk when truncated", "[vcs-patch]") {
  const std::string text =
      "preamble\n"
      "diff --git a/one b/one\n"
      "--- a/one\n"
      "+++ b/one\n"
      "diff --git a/two b/two\n"
      "--- a/two\n"
      "+++ b/two\n"
      "diff --git a/three b/three\n"
      "--- a/three\n";
  const std::string one = "diff --git a/one b/one\n--- a/one\n+++ b/one\n";
  const std::string two = "diff --git a/two b/two\n--- a/two\n+++ b/two\n";
  const std::string three = "diff --git a/three b/three\n--- a/three\n";

  const auto full = splitGitPatch(Patch{text, false});
  REQUIRE(full.size() == 3);
  CHECK(full[0] == one);
  CHECK(full[1] == two);
  CHECK(full[2] == three);

  const auto truncated = splitGitPatch(Patch{text, true});
  REQUIRE(truncated.size() == 2);
  CHECK(truncated[0] == one);
  CHECK(truncated[1] == two);

  CHECK(splitGitPatch(Patch{"", false}).empty());
  CHECK(splitGitPatch(Patch{"diff --git a/only b/only\n", true}).empty());
  CHECK(splitGitPatch(Patch{"no diff here\n", false}).empty());
}

TEST_CASE("vcs patch groups chunks by file with fallback and concatenation", "[vcs-patch]") {
  const std::string chunkOne = "diff --git a/same b/same\n--- a/same\n+++ b/same\n@@ -1 +1 @@\n-a\n+b\n";
  const std::string chunkTwo = "diff --git a/other b/other\n--- a/other\n+++ b/other\n@@ -1 +1 @@\n-c\n+d\n";
  const std::string chunkAgain = "diff --git a/same b/same\n--- a/same\n+++ b/same\n@@ -3 +3 @@\n-e\n+f\n";
  const Patch patch{chunkOne + chunkTwo + chunkAgain, false};

  const FileChunks byFile = chunksByFile(patch, [](int) { return std::optional<std::string>{}; });
  REQUIRE(byFile.entries.size() == 2);
  CHECK(byFile.entries[0].first == "same");
  CHECK(byFile.entries[0].second == chunkOne + chunkAgain);
  CHECK(byFile.entries[1].first == "other");
  CHECK(byFile.entries[1].second == chunkTwo);
  CHECK(byFile.contains("same"));
  CHECK_FALSE(byFile.contains("missing"));
  CHECK(byFile.get("other") == std::optional<std::string>(chunkTwo));
  CHECK_FALSE(byFile.get("missing").has_value());

  // A chunk with no derivable file uses the fallback by index; empty fallback
  // results are skipped. Truncated patches drop the last chunk before grouping.
  const std::string anonymous = "diff --git broken\nbinary\n";
  const std::string anonymousTwo = "diff --git broken-two\nbinary\n";
  const Patch fallbackPatch{anonymous + anonymousTwo, false};
  const FileChunks fallback = chunksByFile(fallbackPatch, [](int index) {
    if (index == 0) return std::optional<std::string>("fallback.txt");
    if (index == 1) return std::optional<std::string>("");
    return std::optional<std::string>{};
  });
  REQUIRE(fallback.entries.size() == 1);
  CHECK(fallback.entries[0].first == "fallback.txt");
  CHECK(fallback.entries[0].second == anonymous);

  const Patch truncatedPatch{chunkOne + chunkTwo, true};
  const FileChunks truncated = chunksByFile(truncatedPatch, [](int) { return std::optional<std::string>{}; });
  REQUIRE(truncated.entries.size() == 1);
  CHECK(truncated.entries[0].first == "same");

  const FileChunks none = chunksByFile(Patch{"diff --git broken\n", false}, nullptr);
  CHECK(none.entries.empty());
}
