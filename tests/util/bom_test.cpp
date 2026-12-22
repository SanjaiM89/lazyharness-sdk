#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "util/bom.hpp"

namespace {

struct Row {
  std::string prefix;
  bool bom;
  std::optional<std::string> expected;
};

const std::vector<Row> rows = {
    {"", false, std::nullopt},
    {"", true, "\xEF\xBB\xBF"},
    {"\xEF\xBB\xBF", false, ""},
    {"\xEF\xBB\xBF", true, std::nullopt},
    {"\xEF\xBB\xBF\xEF\xBB\xBF", false, ""},
    {"\xEF\xBB\xBF\xEF\xBB\xBF", true, "\xEF\xBB\xBF"},
};

void checkRow(size_t index) {
  const Row &row = rows[index];
  const std::string text = "a\xEF\xBB\xBF\xC3\xA9";
  const std::string original = row.prefix + text;
  const std::vector<unsigned char> input(original.begin(), original.end());

  const auto synced = lazycode::util::bom::syncBytes(input, row.bom);
  REQUIRE(synced.text == text);
  if (row.expected) {
    REQUIRE(synced.bytes.has_value());
    REQUIRE(*synced.bytes == *row.expected + text);
  } else {
    REQUIRE_FALSE(synced.bytes.has_value());
  }
  REQUIRE(input == std::vector<unsigned char>(original.begin(), original.end()));
}

}  // namespace

TEST_CASE("syncBytes(\"\")", "[bom]") { checkRow(0); }
TEST_CASE("syncBytes(\"\\uFEFF\") with bom", "[bom]") { checkRow(1); }
TEST_CASE("syncBytes(\"\\uFEFF\") without bom", "[bom]") { checkRow(2); }
TEST_CASE("syncBytes(\"\\uFEFF\\uFEFF\") without bom", "[bom]") { checkRow(3); }
TEST_CASE("syncBytes(\"\\uFEFF\\uFEFF\") with bom", "[bom]") { checkRow(4); }
TEST_CASE("syncBytes keeps a single bom", "[bom]") { checkRow(5); }
