#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/instruction_discovery.hpp"

using namespace lazycode::schema::instruction_discovery;

namespace {

std::string twentyKeepLines(const std::string &first, const std::string &thirdSuffix = "") {
  std::string out = first;
  for (int index = 0; index < 20; ++index) {
    out += "\nkeep " + std::to_string(index);
    if (index == 2) out += thirdSuffix;
  }
  return out;
}

}  // namespace

TEST_CASE("instruction discovery chooses AGENTS.md and optional CLAUDE.md fallback", "[instruction-discovery]") {
  const std::vector<std::string> agentsOnly{"AGENTS.md"};
  const std::vector<std::string> withClaude{"AGENTS.md", "CLAUDE.md"};
  CHECK(filenames(false) == agentsOnly);
  CHECK(filenames(true) == withClaude);
}

TEST_CASE("instruction discovery renders files in order separated by blank lines", "[instruction-discovery]") {
  CHECK(render({}) == "");
  CHECK(render({{"/x/AGENTS.md", ""}}) == "Instructions from: /x/AGENTS.md\n");

  const std::vector<File> files{
      File{"/global/AGENTS.md", "global"},
      File{"/repo/AGENTS.md", "line one\nline two"},
  };
  CHECK(render(files) ==
        "Instructions from: /global/AGENTS.md\nglobal\n\nInstructions from: /repo/AGENTS.md\nline one\nline two");
}

TEST_CASE("instruction discovery update is empty when keyed files are unchanged", "[instruction-discovery]") {
  const std::vector<File> files{
      File{"/a/AGENTS.md", "one"},
      File{"/b/AGENTS.md", "two"},
  };
  CHECK_FALSE(renderUpdate(files, files).has_value());
  CHECK_FALSE(renderUpdate({}, {}).has_value());

  const std::vector<File> reordered{
      File{"/b/AGENTS.md", "two"},
      File{"/a/AGENTS.md", "one"},
  };
  CHECK_FALSE(renderUpdate(files, reordered).has_value());
}

TEST_CASE("instruction discovery reports removals before additions and changes", "[instruction-discovery]") {
  const std::vector<File> previous{
      File{"/global/AGENTS.md", "global"},
      File{"/gone/one.md", "x"},
      File{"/gone/two.md", "y"},
  };
  const std::vector<File> current{
      File{"/new/one.md", "a"},
      File{"/new/two.md", "b"},
  };
  const auto removedAndAdded = renderUpdate(previous, current);
  REQUIRE(removedAndAdded.has_value());
  CHECK(*removedAndAdded ==
        "The instructions from /global/AGENTS.md no longer apply.\n\n"
        "The instructions from /gone/one.md no longer apply.\n\n"
        "The instructions from /gone/two.md no longer apply.\n\n"
        "New instructions apply from:\nInstructions from: /new/one.md\na\n\n"
        "New instructions apply from:\nInstructions from: /new/two.md\nb");

  const std::vector<File> beforeMixed{
      File{"/global/AGENTS.md", "global"},
      File{"/repo/AGENTS.md", "old one\nold two\nold three\nold four"},
  };
  const std::vector<File> afterMixed{
      File{"/repo/AGENTS.md", "new"},
      File{"/repo/packages/AGENTS.md", "package"},
  };
  const auto mixed = renderUpdate(beforeMixed, afterMixed);
  REQUIRE(mixed.has_value());
  CHECK(*mixed ==
        "The instructions from /global/AGENTS.md no longer apply.\n\n"
        "New instructions apply from:\nInstructions from: /repo/packages/AGENTS.md\npackage\n\n"
        "The instructions changed:\nInstructions from: /repo/AGENTS.md\nnew");
}

TEST_CASE("instruction discovery prefers a concise context-three diff", "[instruction-discovery]") {
  const std::vector<File> previous{
      File{"/global/AGENTS.md", "global"},
      File{"/repo/AGENTS.md", twentyKeepLines("old")},
  };
  const std::vector<File> current{
      File{"/global/AGENTS.md", "global"},
      File{"/repo/AGENTS.md", twentyKeepLines("new")},
  };
  const auto update = renderUpdate(previous, current);
  REQUIRE(update.has_value());
  CHECK(*update ==
        "The instructions from /repo/AGENTS.md changed. Here's the diff:\n"
        "```diff\n"
        "@@ -1,4 +1,4 @@\n"
        "-old\n"
        "+new\n"
        " keep 0\n"
        " keep 1\n"
        " keep 2\n"
        "```");
  CHECK(update->find("global") == std::string::npos);
}

TEST_CASE("instruction discovery falls back to replacement for a large rewrite", "[instruction-discovery]") {
  const std::vector<File> previous{File{"/repo/AGENTS.md", "old one\nold two\nold three\nold four"}};
  const std::vector<File> current{File{"/repo/AGENTS.md", "new"}};
  const auto update = renderUpdate(previous, current);
  REQUIRE(update.has_value());
  CHECK(*update == "The instructions changed:\nInstructions from: /repo/AGENTS.md\nnew");
}

TEST_CASE("instruction discovery trims trailing JavaScript whitespace from a diff patch",
          "[instruction-discovery]") {
  const std::vector<File> previous{File{"/repo/AGENTS.md", twentyKeepLines("old", "   ")}};
  const std::vector<File> current{File{"/repo/AGENTS.md", twentyKeepLines("new", "   ")}};
  const auto update = renderUpdate(previous, current);
  REQUIRE(update.has_value());
  CHECK(update->ends_with(" keep 1\n keep 2\n```"));

  const std::string unicodeSpaces = "\xE3\x80\x80\xC2\xA0\xE2\x80\xA8";
  const std::vector<File> beforeUnicode{File{"/repo/AGENTS.md", twentyKeepLines("old", unicodeSpaces)}};
  const std::vector<File> afterUnicode{File{"/repo/AGENTS.md", twentyKeepLines("new", unicodeSpaces)}};
  const auto unicodeUpdate = renderUpdate(beforeUnicode, afterUnicode);
  REQUIRE(unicodeUpdate.has_value());
  CHECK(unicodeUpdate->ends_with(" keep 1\n keep 2\n```"));
}
