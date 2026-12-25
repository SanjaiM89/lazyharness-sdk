#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>

#include <nlohmann/json.hpp>

#include "schema/tool_file_diff.hpp"
#include "util/codemode_zstd.hpp"

using namespace lazycode::schema::tool_file_diff;

namespace {

nlohmann::json loadReference() {
  std::ifstream input(std::string(TEST_DATA_DIR) + "/file_diff_reference.json.zst", std::ios::binary);
  REQUIRE(input.good());
  const std::string compressed((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  return nlohmann::json::parse(lazycode::util::codemode_zstd::decompress(compressed));
}

}  // namespace

// The fixture stores createTwoFilesPatch/diffLines 8.0.4 outputs for the
// upstream texts and deterministic generated corpus.
TEST_CASE("gives the same patch and counts as diffing twice", "[tool-file-diff]") {
  const nlohmann::json reference = loadReference();
  REQUIRE(reference.contains("cases"));
  REQUIRE(reference["cases"].size() == 2916);

  std::size_t index = 0;
  for (const auto &entry : reference["cases"]) {
    INFO("case index: " << index);
    const std::string before = entry["before"].get<std::string>();
    const std::string after = entry["after"].get<std::string>();
    const lazycode::schema::file_diff::Info result = fileDiff("src/a.ts", before, after);

    CHECK(result.file == entry["file"].get<std::string>());
    CHECK(result.patch == entry["patch"].get<std::string>());
    CHECK(result.additions == entry["additions"].get<std::int64_t>());
    CHECK(result.deletions == entry["deletions"].get<std::int64_t>());
    CHECK(result.status == lazycode::schema::file_diff::Status::modified);
    ++index;
  }
}

TEST_CASE("file diff carries the requested status", "[tool-file-diff]") {
  using lazycode::schema::file_diff::Status;
  CHECK(fileDiff("new.txt", "", "a\n", Status::added).status == Status::added);
  CHECK(fileDiff("old.txt", "a\n", "", Status::deleted).status == Status::deleted);
  CHECK(fileDiff("mod.txt", "a\n", "b\n", Status::modified).status == Status::modified);
  CHECK(fileDiff("new.txt", "a\n", "b\n", Status::added).status == Status::added);
}
