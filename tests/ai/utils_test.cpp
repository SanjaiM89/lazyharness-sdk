#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

#include "ai/secret.hpp"
#include "ai/utils/bytes.hpp"
#include "ai/utils/sanitize.hpp"
#include "ai/schema/tools.hpp"
#include "util/js_text.hpp"

using namespace lazycode::ai;
using namespace lazycode::ai::utils;
using lazycode::schema::Json;

TEST_CASE("secrets never print their value", "[ai-utils]") {
  const Secret secret = Secret::make("sk-live-123");
  REQUIRE(secret.toString() == "<redacted>");
  REQUIRE(secret.toJSON() == "<redacted>");
  std::ostringstream out;
  out << secret;
  REQUIRE(out.str() == "<redacted>");
  REQUIRE(Secret::value(secret) == "sk-live-123");
  REQUIRE(Secret::value(std::string("plain")) == "plain");
  REQUIRE(!Secret::isPlaceholder(secret));
  REQUIRE(Secret::isPlaceholder(Secret::make("<redacted>")));
}

TEST_CASE("concatBytes joins chunks", "[ai-utils]") {
  REQUIRE(concatBytes({{1, 2, 3}}) == std::vector<uint8_t>{1, 2, 3});
  REQUIRE(concatBytes({{1}, {2, 3}, {}, {4}}) == std::vector<uint8_t>{1, 2, 3, 4});
  REQUIRE(concatBytes({}).empty());
}

TEST_CASE("toWellFormed replaces lone surrogates", "[ai-utils]") {
  using lazycode::util::isWellFormed;
  using lazycode::util::toWellFormed;
  REQUIRE(toWellFormed(u"a\xD83D\xDE00" u"b") == u"a\xD83D\xDE00" u"b");
  REQUIRE(toWellFormed(u"a\xD83D" u"b") == u"a\xFFFD" u"b");
  REQUIRE(toWellFormed(u"a\xDE00" u"b") == u"a\xFFFD" u"b");
  REQUIRE(isWellFormed(toWellFormed(u"\xD800" u"x" u"\xDC00")));
}

TEST_CASE("sanitizeSurrogates keeps well-formed text and fixes invalid bytes", "[ai-utils]") {
  REQUIRE(sanitizeSurrogates(std::string("h\xC3\xA9llo")) == "h\xC3\xA9llo");
  const std::string fixed = sanitizeSurrogates(std::string("a\xFF\xFEz", 4));
  REQUIRE(fixed != std::string("a\xFF\xFEz", 4));
  REQUIRE(fixed.find("a") == 0);
  REQUIRE(fixed.find("z") != std::string::npos);
}

TEST_CASE("sanitizeSurrogates walks JSON values and keys", "[ai-utils]") {
  const Json clean = Json{{"a", "ok"}, {"b", Json::array({"fine", 1, true})}};
  REQUIRE(sanitizeSurrogates(clean) == clean);
  const Json dirty = Json{{"a", std::string("x\xFF")}, {"k\xFF", Json::array({std::string("\xFEy")})}};
  const Json fixed = sanitizeSurrogates(dirty);
  REQUIRE(fixed["a"] == Json("x\uFFFD"));
  REQUIRE(fixed.contains("k\uFFFD"));
}

TEST_CASE("default tool result values are text or json", "[ai-utils]") {
  using lazycode::ai::schema::defaultToolResultValue;
  using lazycode::ai::schema::ToolResultJson;
  using lazycode::ai::schema::ToolResultText;
  REQUIRE(std::holds_alternative<ToolResultText>(defaultToolResultValue(Json("hello"))));
  REQUIRE(std::get<ToolResultText>(defaultToolResultValue(Json("hello"))).value == "hello");
  REQUIRE(std::holds_alternative<ToolResultJson>(defaultToolResultValue(Json{{"a", 1}})));
}
