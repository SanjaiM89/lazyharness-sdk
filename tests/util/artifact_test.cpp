#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>
#include <vector>

#include "util/artifact.hpp"

using lazycode::util::artifactKind;
using lazycode::util::ArtifactKind;
using lazycode::util::toString;

TEST_CASE("classifies artifact extensions", "[artifact]") {
  const std::vector<std::pair<std::string, std::string>> rows = {
      {"shot.PNG", "image"},       {"logo.svg", "svg"},        {"song.mp3", "audio"},
      {"demo.mp4", "video"},       {"clip.webm", "video"},     {"paper.pdf", "pdf"},
      {"out/index.html", "html"},  {"README.md", "markdown"},  {"flow.mmd", "mermaid"},
      {"data.csv", "table"},       {"data.tsv", "table"},      {"Inter.woff2", "font"},
      {"report.docx", "document"}, {"budget.XLSX", "spreadsheet"}, {"deck.pptx", "presentation"},
      {"legacy.doc", "text"},      {"src/app.ts", "text"},     {"Makefile", "text"},
      {".env", "text"},            {"archive.tar.gz", "text"},
  };
  for (const auto &[path, kind] : rows) REQUIRE(toString(artifactKind(path)) == kind);
}
