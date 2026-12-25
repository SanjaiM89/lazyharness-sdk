#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "util/patch.hpp"

namespace {

using namespace lazycode::util::patch;

std::vector<Hunk> parseOk(std::string_view input) {
  auto parsed = parse(input);
  if (!parsed.hasValue()) INFO(message(parsed.error()));
  REQUIRE(parsed.hasValue());
  return *parsed;
}

std::string parseError(std::string_view input) {
  auto parsed = parse(input);
  REQUIRE_FALSE(parsed.hasValue());
  return message(parsed.error());
}

UpdateFileChunk chunk(std::vector<std::string> oldLines, std::vector<std::string> newLines,
                      std::optional<std::string> changeContext = std::nullopt,
                      std::optional<bool> endOfFile = std::nullopt) {
  return UpdateFileChunk{std::move(oldLines), std::move(newLines), std::move(changeContext), endOfFile};
}

Hunk addHunk(std::string path, std::string contents) {
  return AddHunk{std::move(path), std::move(contents)};
}

Hunk deleteHunk(std::string path) { return DeleteHunk{std::move(path)}; }

Hunk updateHunk(std::string path, std::vector<UpdateFileChunk> chunks, std::optional<std::string> movePath = std::nullopt) {
  return UpdateHunk{std::move(path), std::move(movePath), std::move(chunks)};
}

FileUpdate deriveOk(const std::string &path, const std::vector<UpdateFileChunk> &chunks, const std::string &original) {
  return derive(path, chunks, original);
}

std::string deriveError(const std::string &path, const std::vector<UpdateFileChunk> &chunks,
                        const std::string &original) {
  try {
    derive(path, chunks, original);
  } catch (const std::exception &error) {
    return error.what();
  }
  FAIL("expected derive to throw");
  return {};
}

}  // namespace

TEST_CASE("parses add, update, and delete hunks", "[patch]") {
  const auto hunks = parseOk(
      "*** Begin Patch\n*** Add File: add.txt\n+added\n*** Update File: update.txt\n@@ section\n-old\n+new\n*** Delete File: delete.txt\n*** End Patch");
  REQUIRE(hunks == std::vector<Hunk>{
                      addHunk("add.txt", "added\n"),
                      updateHunk("update.txt", {chunk({"old"}, {"new"}, "section")}),
                      deleteHunk("delete.txt"),
                  });
}

TEST_CASE("parses an empty patch", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n*** End Patch").empty());
}

TEST_CASE("keeps a final empty + line of an added file", "[patch]") {
  const auto add = [](const std::string &lines) {
    return parseOk("*** Begin Patch\n*** Add File: a.md\n" + lines + "*** End Patch");
  };
  REQUIRE(add("+# Title\n+\n") == std::vector<Hunk>{addHunk("a.md", "# Title\n\n")});
  REQUIRE(add("+\n") == std::vector<Hunk>{addHunk("a.md", "\n")});
  REQUIRE(add("") == std::vector<Hunk>{addHunk("a.md", "")});
}

TEST_CASE("ignores a Codex environment preamble", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n*** Environment ID: remote\n*** Add File: file.txt\n+content\n*** End Patch") ==
          std::vector<Hunk>{addHunk("file.txt", "content\n")});
}

TEST_CASE("parses a file move", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n*** Update File: old.txt\n*** Move to: new.txt\n@@\n-old\n+new\n*** End Patch") ==
          std::vector<Hunk>{updateHunk("old.txt", {chunk({"old"}, {"new"})}, "new.txt")});
}

TEST_CASE("identifies the missing patch boundary", "[patch]") {
  REQUIRE(parseError("This is not a valid patch") == "The first line of the patch must be '*** Begin Patch'");
  REQUIRE(parseError("*** Begin Patch\n*** Add File: add.txt\n+added") ==
          "The last line of the patch must be '*** End Patch'");
  REQUIRE(parseError("extra\n*** Begin Patch\n*** End Patch") ==
          "The first line of the patch must be '*** Begin Patch'");
  REQUIRE(parseError("*** Begin Patch\n*** Add File: add.txt\n+added\n*** End Patch\nextra") ==
          "The last line of the patch must be '*** End Patch'");
}

TEST_CASE("allows whitespace after the end marker", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n*** Add File: add.txt\n+added\n*** End Patch\n \t\n") ==
          std::vector<Hunk>{addHunk("add.txt", "added\n")});
}

TEST_CASE("strips a heredoc wrapper", "[patch]") {
  REQUIRE(parseOk("cat <<'EOF'\n*** Begin Patch\n*** Add File: add.txt\n+added\n*** End Patch\nEOF") ==
          std::vector<Hunk>{addHunk("add.txt", "added\n")});
}

TEST_CASE("strips a heredoc wrapper without cat", "[patch]") {
  REQUIRE(parseOk("<<EOF\n*** Begin Patch\n*** Add File: add.txt\n+added\n*** End Patch\nEOF") ==
          std::vector<Hunk>{addHunk("add.txt", "added\n")});
}

TEST_CASE("strips quoted heredoc wrappers", "[patch]") {
  const std::string patch = "*** Begin Patch\n*** Add File: add.txt\n+added\n*** End Patch";
  REQUIRE(parseOk("<<'EOF'\n" + patch + "\nEOF") == std::vector<Hunk>{addHunk("add.txt", "added\n")});
  REQUIRE(parseOk("<<\"EOF\"\n" + patch + "\nEOF") == std::vector<Hunk>{addHunk("add.txt", "added\n")});
}

TEST_CASE("rejects malformed heredoc wrappers", "[patch]") {
  const std::string patch = "*** Begin Patch\n*** Add File: add.txt\n+added\n*** End Patch";
  REQUIRE(parseError("<<\"EOF'\n" + patch + "\nEOF") == "The first line of the patch must be '*** Begin Patch'");
  REQUIRE(parseError("<<EOF\n*** Begin Patch\n*** Add File: add.txt\n+added\nEOF") ==
          "The last line of the patch must be '*** End Patch'");
}

TEST_CASE("parses a whitespace-padded hunk header", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n  *** Update File: foo.txt\n@@\n-old\n+new\n*** End Patch") ==
          std::vector<Hunk>{updateHunk("foo.txt", {chunk({"old"}, {"new"})})});
}

TEST_CASE("parses leading and trailing whitespace around patch markers", "[patch]") {
  REQUIRE(parseOk(" *** Begin Patch\n*** Update File: file.txt\n@@\n-one\n+two\n*** End Patch ") ==
          std::vector<Hunk>{updateHunk("file.txt", {chunk({"one"}, {"two"})})});
}

TEST_CASE("parses whitespace on the inner sides of patch marker lines", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch \n*** Update File: file.txt\n@@\n-one\n+two\n *** End Patch") ==
          std::vector<Hunk>{updateHunk("file.txt", {chunk({"one"}, {"two"})})});
}

TEST_CASE("strips one carriage return from CRLF patch lines", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\r\n*** Update File: file.txt\r\n@@\r\n-old\r\n+new\r\n*** End Patch\r\n") ==
          std::vector<Hunk>{updateHunk("file.txt", {chunk({"old"}, {"new"})})});
}

TEST_CASE("preserves an extra carriage return in CRLF patch lines", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\r\n*** Update File: file.txt\r\n@@\r\n-old\r\r\n+new\r\n*** End Patch\r\n") ==
          std::vector<Hunk>{updateHunk("file.txt", {chunk({"old\r"}, {"new"})})});
}

TEST_CASE("preserves the end-of-file marker", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n*** Update File: file.txt\n@@\n+quux\n*** End of File\n\n*** End Patch") ==
          std::vector<Hunk>{updateHunk("file.txt", {chunk({}, {"quux"}, std::nullopt, true)})});
}

TEST_CASE("allows an end-of-file marker before an explicit chunk", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n*** Update File: file.txt\n*** End of File\n@@\n-old\n+new\n*** End Patch") ==
          std::vector<Hunk>{updateHunk("file.txt", {chunk({"old"}, {"new"})})});
}

TEST_CASE("allows an end-of-file marker before an implicit chunk and move", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n*** Update File: file.txt\n*** End of File\n-old\n+new\n*** End Patch") ==
          std::vector<Hunk>{updateHunk("file.txt", {chunk({"old"}, {"new"})})});
  REQUIRE(parseOk(
              "*** Begin Patch\n*** Update File: old.txt\n*** End of File\n*** Move to: new.txt\n@@\n-old\n+new\n*** End Patch") ==
          std::vector<Hunk>{updateHunk("old.txt", {chunk({"old"}, {"new"})}, "new.txt")});
}

TEST_CASE("derives fuzzy line updates while preserving BOM", "[patch]") {
  const auto update = deriveOk("update.txt", {chunk({"  old   "}, {"new"})}, "\xEF\xBB\xBFold\n");
  REQUIRE(update == FileUpdate{"new\n", true});
  REQUIRE(joinBom(update.content, update.bom) == std::string("\xEF\xBB\xBFnew\n"));
}

TEST_CASE("derives multiple update chunks", "[patch]") {
  const auto update = deriveOk(
      "update.txt", {chunk({"line 2"}, {"LINE 2"}), chunk({"line 4"}, {"LINE 4"})},
      "line 1\nline 2\nline 3\nline 4\n");
  REQUIRE(update.content == "line 1\nLINE 2\nline 3\nLINE 4\n");
}

TEST_CASE("preserves equal-offset insertion order and frozen chunks", "[patch]") {
  for (const std::string original : {"", "original\n"}) {
    const std::vector<UpdateFileChunk> chunks = {
        chunk({}, {"first"}),
        chunk({}, {"second", "third"}),
    };
    const FileUpdate expected{original + "first\nsecond\nthird\n", false};
    REQUIRE(deriveOk("update.txt", chunks, original) == expected);
    REQUIRE(deriveOk("update.txt", chunks, original) == expected);
  }
}

TEST_CASE("applies a pure-addition chunk after an earlier replacement", "[patch]") {
  const auto update = deriveOk(
      "update.txt",
      {chunk({}, {"after-context", "second-line"}), chunk({"line1", "line2", "line3"}, {"line1", "line2-replacement"})},
      "line1\nline2\nline3\n");
  REQUIRE(update.content == "line1\nline2-replacement\nafter-context\nsecond-line\n");
}

TEST_CASE("applies a deletion-only update chunk", "[patch]") {
  const auto update = deriveOk("update.txt", {chunk({"line1", "line2", "line3"}, {"line1", "line3"})},
                               "line1\nline2\nline3\n");
  REQUIRE(update.content == "line1\nline3\n");
}

TEST_CASE("updates empty files and adds a trailing newline", "[patch]") {
  REQUIRE(deriveOk("empty.txt", {chunk({}, {"First line"})}, "").content == "First line\n");
  REQUIRE(deriveOk("no-newline.txt", {chunk({"old"}, {"new"})}, "old").content == "new\n");
}

TEST_CASE("preserves a trailing blank line", "[patch]") {
  REQUIRE(deriveOk("untouched.txt", {}, "a\n\n").content == "a\n\n");
  REQUIRE(deriveOk("update.txt", {chunk({"a"}, {"b"})}, "a\n\n").content == "b\n\n");
  REQUIRE(deriveOk("multiple.txt", {chunk({"a"}, {"b"})}, "a\n\n\n").content == "b\n\n\n");
}

TEST_CASE("disambiguates updates with change context", "[patch]") {
  const auto update = deriveOk("update.txt", {chunk({"x=10"}, {"x=11"}, "fn b")}, "fn a\nx=10\nfn b\nx=10\n");
  REQUIRE(update.content == "fn a\nx=10\nfn b\nx=11\n");
}

TEST_CASE("matches leading, trailing, and Unicode punctuation differences", "[patch]") {
  REQUIRE(deriveOk("leading.txt", {chunk({"line"}, {"next"})}, "  line\n").content == "next\n");
  REQUIRE(deriveOk("trailing.txt", {chunk({"line"}, {"next"})}, "line  \n").content == "next\n");
  REQUIRE(deriveOk("unicode.txt", {chunk({"He said \"hello\""}, {"He said \"hi\""})}, "He said “hello”\n").content ==
          "He said \"hi\"\n");
}

TEST_CASE("matches canonically equivalent context and old lines without rewriting the rest of the file", "[patch]") {
  const auto result = deriveOk("coffee.txt", {chunk({"the\u0301"}, {"tea"}, "café")}, "cafe\u0301\nthé\n");
  REQUIRE(result.content == "cafe\u0301\ntea\n");
}

TEST_CASE("matches Unicode minus signs and spaces", "[patch]") {
  REQUIRE(deriveOk("minus.txt", {chunk({"value - 1"}, {"value - 2"})}, "value − 1\n").content == "value - 2\n");
  const std::vector<std::string> spaces = {
      "\u00A0", "\u2002", "\u2003", "\u2004", "\u2005", "\u2006", "\u2007",
      "\u2008", "\u2009", "\u200A", "\u202F", "\u205F", "\u3000",
  };
  for (const auto &space : spaces) {
    REQUIRE(deriveOk("spaces.txt", {chunk({"hello world"}, {"hello there"})}, "hello" + space + "world\n").content ==
            "hello there\n");
  }
}

TEST_CASE("does not normalize ellipses", "[patch]") {
  REQUIRE(deriveError("ellipsis.txt", {chunk({"wait..."}, {"done"})}, "wait…\n").starts_with("Failed to find expected lines"));
}

TEST_CASE("prefers a later exact match over an earlier normalized match", "[patch]") {
  const auto update = deriveOk("quotes.txt", {chunk({"He said \"hello\""}, {"He said \"goodbye\""})},
                               "He said “hello”\nmiddle\nHe said \"hello\"\n");
  REQUIRE(update.content == "He said “hello”\nmiddle\nHe said \"goodbye\"\n");
}

TEST_CASE("matches EOF-anchored chunks from the end", "[patch]") {
  const auto update = deriveOk("update.txt", {chunk({"marker", "end"}, {"marker changed", "end"}, std::nullopt, true)},
                               "marker\nmiddle\nmarker\nend\n");
  REQUIRE(update.content == "marker\nmiddle\nmarker changed\nend\n");
}

TEST_CASE("does not fall back to a non-EOF match", "[patch]") {
  REQUIRE(deriveError("update.txt", {chunk({"marker", "end"}, {"changed", "end"}, std::nullopt, true)},
                      "marker\nend\nmiddle\n").starts_with("Failed to find expected lines"));
}

TEST_CASE("identifies a missing blank line", "[patch]") {
  REQUIRE(deriveError("update.txt", {chunk({""}, {"added"})}, "content\n") ==
          "Failed to find an expected blank line in update.txt");
}

TEST_CASE("parses an update without an explicit first chunk header", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n*** Update File: file.txt\n import foo\n+bar\n*** End Patch") ==
          std::vector<Hunk>{updateHunk("file.txt", {chunk({"import foo"}, {"import foo", "bar"})})});
}

TEST_CASE("keeps indented update markers as context lines", "[patch]") {
  REQUIRE(parseOk(
              "*** Begin Patch\n*** Update File: a.txt\n@@\n-old a\n+new a\n *** Update File: b.txt\n@@\n-old b\n+new b\n*** End Patch") ==
          std::vector<Hunk>{updateHunk("a.txt",
                                       {chunk({"old a", "*** Update File: b.txt"}, {"new a", "*** Update File: b.txt"}),
                                        chunk({"old b"}, {"new b"})})});
}

TEST_CASE("keeps indented move and EOF markers as context lines", "[patch]") {
  REQUIRE(parseOk(
              "*** Begin Patch\n*** Update File: file.txt\n@@\n before\n *** Move to: moved.txt\n *** End of File\n*** End Patch") ==
          std::vector<Hunk>{updateHunk(
              "file.txt", {chunk({"before", "*** Move to: moved.txt", "*** End of File"},
                                 {"before", "*** Move to: moved.txt", "*** End of File"})})});
}

TEST_CASE("preserves update context indentation", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n*** Update File: file.txt\n@@   section\n-old\n+new\n*** End Patch") ==
          std::vector<Hunk>{updateHunk("file.txt", {chunk({"old"}, {"new"}, "  section")})});
}

TEST_CASE("preserves bare empty update lines as context", "[patch]") {
  REQUIRE(parseOk("*** Begin Patch\n*** Update File: file.txt\n@@\n context before\n\n context after\n*** End Patch") ==
          std::vector<Hunk>{updateHunk(
              "file.txt", {chunk({"context before", "", "context after"}, {"context before", "", "context after"})})});
}

TEST_CASE("rejects invalid add and delete lines", "[patch]") {
  REQUIRE(parseError("*** Begin Patch\n*** Add File: file.txt\nbad\n*** End Patch") ==
          "Invalid hunk at line 3: Invalid Add File line for 'file.txt': expected a line starting with '+', got 'bad'");
  REQUIRE(parseError("*** Begin Patch\n*** Delete File: file.txt\nbad\n*** End Patch") ==
          "Invalid hunk at line 3: Unexpected line after Delete File 'file.txt': 'bad'. Delete hunks do not contain body lines");
  REQUIRE(parseError("*** Begin Patch\n*** Delete File: file.txt\n*** Frobnicate File: next.txt\n*** End Patch")
              .starts_with("Invalid hunk at line 3: '*** Frobnicate File: next.txt' is not a valid hunk header"));
}

TEST_CASE("rejects an empty update hunk", "[patch]") {
  REQUIRE(parseError("*** Begin Patch\n*** Update File: file.txt\n*** End Patch") ==
          "Invalid hunk at line 2: Update file hunk for path 'file.txt' is empty");
  REQUIRE(parseError(
              "*** Begin Patch\n*** Update File: old.txt\n*** Move to: new.txt\n*** Delete File: other.txt\n*** End Patch") ==
          "Invalid hunk at line 2: Update file hunk for path 'old.txt' is empty");
  REQUIRE(parseError("*** Begin Patch\n*** Update File: file.txt\n*** End of File\n*** End Patch") ==
          "Invalid hunk at line 2: Update file hunk for path 'file.txt' is empty");
}

TEST_CASE("rejects an empty update chunk", "[patch]") {
  REQUIRE(parseError("*** Begin Patch\n*** Update File: file.txt\n@@\n*** End Patch") ==
          "Invalid hunk at line 4: Update hunk does not contain any lines");
  REQUIRE(parseError("*** Begin Patch\n*** Update File: file.txt\n@@\n*** End of File\n*** End Patch") ==
          "Invalid hunk at line 4: Update hunk does not contain any lines");
  REQUIRE(parseError("*** Begin Patch\n*** Update File: file.txt\n@@\n@@\n-old\n+new\n*** End Patch")
              .starts_with("Invalid hunk at line 4: Unexpected line found in update hunk: '@@'"));
  REQUIRE(parseError(
              "*** Begin Patch\n*** Update File: file.txt\n@@\n*** Update File: other.txt\n@@\n-old\n+new\n*** End Patch")
              .starts_with("Invalid hunk at line 4: Unexpected line found in update hunk: '*** Update File: other.txt'"));
  REQUIRE(parseError("*** Begin Patch\n*** Update File: file.txt\n@@\nbad\n*** End Patch")
              .starts_with("Invalid hunk at line 4: Unexpected line found in update hunk: 'bad'"));
}

TEST_CASE("rejects an invalid update line", "[patch]") {
  REQUIRE(parseError("*** Begin Patch\n*** Update File: file.txt\n@@\n-old\nbad\n*** End Patch") ==
          "Invalid hunk at line 5: Expected update hunk to start with a @@ context marker, got: 'bad'");
  REQUIRE(parseError("*** Begin Patch\n*** Update File: file.txt\n@@foo\n*** End Patch")
              .starts_with("Invalid hunk at line 3: Unexpected line found in update hunk: '@@foo'"));
  REQUIRE(parseError("*** Begin Patch\n*** Update File: file.txt\n@@\n-old\n*** Frobnicate File: foo\n*** End Patch") ==
          "Invalid hunk at line 5: Expected update hunk to start with a @@ context marker, got: '*** Frobnicate File: foo'");
}

TEST_CASE("rejects invalid and pathless hunk headers", "[patch]") {
  REQUIRE(parseError("*** Begin Patch\n*** Frobnicate File: foo\n*** End Patch")
              .starts_with("Invalid hunk at line 2: '*** Frobnicate File: foo' is not a valid hunk header"));
  REQUIRE(parseError("*** Begin Patch\n*** Add File:\n*** End Patch")
              .starts_with("Invalid hunk at line 2: '*** Add File:' is not a valid hunk header"));
  for (const std::string header : {"*** Add File: ", "*** Delete File: ", "*** Update File: "}) {
    std::string trimmed = header;
    while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) trimmed.pop_back();
    REQUIRE(parseError("*** Begin Patch\n" + header + "\n*** End Patch")
                .starts_with("Invalid hunk at line 2: '" + trimmed + "' is not a valid hunk header"));
  }
  REQUIRE(parseError("*** Begin Patch\n*** Update File: old.txt\n*** Move to: \n@@\n-old\n+new\n*** End Patch") ==
          "Invalid hunk at line 3: Move destination for 'old.txt' must not be empty");
}
