#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "support/awaitable.hpp"
#include "util/stream.hpp"

namespace {

using lazycode::util::Stream;

Stream<std::string, int> bytes(std::vector<std::string> chunks) {
  return lazycode::util::fromArray<std::string, int>(std::move(chunks));
}

}  // namespace

TEST_CASE("decodeText joins a sequence split across chunks", "[stream]") {
  const auto result = runAwaitable(lazycode::util::runCollect(
      lazycode::util::decodeText(bytes({"\xE2\x82", "\xAC"}))));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"", "\xE2\x82\xAC", ""});
}

TEST_CASE("decodeText replaces invalid bytes with U+FFFD", "[stream]") {
  const auto result = runAwaitable(lazycode::util::runCollect(
      lazycode::util::decodeText(bytes({"\xFF", "\xC3\x28"}))));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"\xEF\xBF\xBD", "\xEF\xBF\xBD(", ""});
}

TEST_CASE("decodeText flushes an incomplete tail as U+FFFD", "[stream]") {
  const auto result = runAwaitable(lazycode::util::runCollect(
      lazycode::util::decodeText(bytes({"\xE2\x82"}))));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"", "\xEF\xBF\xBD"});
}

TEST_CASE("splitLines splits across chunks and drops CR", "[stream]") {
  const auto result = runAwaitable(lazycode::util::runCollect(
      lazycode::util::splitLines(bytes({"a\r\nb", "\nc"}))));
  REQUIRE(result);
  REQUIRE(result.value() == std::vector<std::string>{"a", "b", "c"});
}

TEST_CASE("mkString emits the whole stream once", "[stream]") {
  auto stream = lazycode::util::mkString(bytes({"a", "b"}));
  const auto first = runAwaitable(stream.next());
  REQUIRE(first);
  REQUIRE(first.value().has_value());
  REQUIRE(*first.value() == "ab");
  const auto second = runAwaitable(stream.next());
  REQUIRE(second);
  REQUIRE(!second.value().has_value());
}
