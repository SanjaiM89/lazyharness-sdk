#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "util/patch.hpp"

using namespace lazycode::util::patch;

TEST_CASE("parses update hunks and derives the new file", "[patch]") {
  const std::string text =
      "*** Begin Patch\n"
      "*** Update File: src/a.ts\n"
      "@@ function main() {\n"
      "-  old\n"
      "+  next\n"
      " }\n"
      "*** End Patch";
  const auto parsed = parse(text);
  REQUIRE(parsed.hasValue());
  REQUIRE(parsed->size() == 1);
  const auto &update = std::get<UpdateHunk>(parsed->at(0));
  REQUIRE(update.path == "src/a.ts");
  REQUIRE(update.chunks.size() == 1);
  REQUIRE(update.chunks[0].changeContext == std::optional<std::string>("function main() {"));
  const FileUpdate derived = derive(update.path, update.chunks,
                                    "function main() {\n  old\n}\n");
  REQUIRE(derived.content == "function main() {\n  next\n}\n");
  REQUIRE_FALSE(derived.bom);
}

TEST_CASE("parses add and delete hunks", "[patch]") {
  const std::string text =
      "*** Begin Patch\n"
      "*** Add File: new.txt\n"
      "+hello\n"
      "+world\n"
      "*** Delete File: gone.txt\n"
      "*** End Patch";
  const auto parsed = parse(text);
  REQUIRE(parsed.hasValue());
  REQUIRE(parsed->size() == 2);
  REQUIRE(std::get<AddHunk>((*parsed)[0]).contents == "hello\nworld\n");
  REQUIRE(std::get<DeleteHunk>((*parsed)[1]).path == "gone.txt");
}

TEST_CASE("reports missing boundaries", "[patch]") {
  const auto first = parse("*** Update File: a\n*** End Patch");
  REQUIRE_FALSE(first.hasValue());
  REQUIRE(message(first.error()) == "The first line of the patch must be '*** Begin Patch'");
  const auto last = parse("*** Begin Patch\n*** Update File: a");
  REQUIRE_FALSE(last.hasValue());
  REQUIRE(message(last.error()) == "The last line of the patch must be '*** End Patch'");
}

TEST_CASE("reports an invalid hunk header", "[patch]") {
  const auto parsed = parse("*** Begin Patch\n*** Nope: a\n*** End Patch");
  REQUIRE_FALSE(parsed.hasValue());
  REQUIRE(message(parsed.error()) ==
          "Invalid hunk at line 2: '*** Nope: a' is not a valid hunk header. Valid hunk headers: '*** Add File: "
          "{path}', '*** Delete File: {path}', '*** Update File: {path}'");
}

TEST_CASE("honours an end-of-file chunk and keeps the BOM", "[patch]") {
  const std::string bom = "\xEF\xBB\xBF";
  const std::string text =
      "*** Begin Patch\n"
      "*** Update File: a.txt\n"
      "@@\n"
      "-tail\n"
      "+end\n"
      "*** End of File\n"
      "*** End Patch";
  const auto parsed = parse(text);
  REQUIRE(parsed.hasValue());
  const auto &update = std::get<UpdateHunk>((*parsed)[0]);
  const FileUpdate derived = derive(update.path, update.chunks, bom + "head\ntail\n");
  REQUIRE(derived.content == "head\nend\n");
  REQUIRE(derived.bom);
}

TEST_CASE("supports move destinations", "[patch]") {
  const std::string text =
      "*** Begin Patch\n"
      "*** Update File: from.txt\n"
      "*** Move to: to.txt\n"
      "@@\n"
      "-a\n"
      "+b\n"
      "*** End Patch";
  const auto parsed = parse(text);
  REQUIRE(parsed.hasValue());
  const auto &update = std::get<UpdateHunk>((*parsed)[0]);
  REQUIRE(update.movePath == std::optional<std::string>("to.txt"));
  REQUIRE(derive(update.path, update.chunks, "a\n").content == "b\n");
}

TEST_CASE("unwraps a heredoc", "[patch]") {
  const std::string text =
      "cat <<'EOF'\n"
      "*** Begin Patch\n"
      "*** Add File: a.txt\n"
      "+x\n"
      "*** End Patch\n"
      "EOF";
  const auto parsed = parse(text);
  REQUIRE(parsed.hasValue());
  REQUIRE(std::get<AddHunk>((*parsed)[0]).contents == "x\n");
}
