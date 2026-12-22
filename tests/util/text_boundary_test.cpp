#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "util/js_text.hpp"
#include "util/text_boundary.hpp"

using lazycode::util::text_boundary::head;
using lazycode::util::text_boundary::tail;

TEST_CASE("every head and tail keeps whole characters within the limit", "[text-boundary]") {
  const std::vector<std::u16string> samples = {u"", u"ascii", u"ab\U0001F600cd", u"\U0001F600\xE9\u20AC\uFFFD\U0001F600"};
  for (const auto &text : samples) {
    for (int64_t limit = 0; limit <= static_cast<int64_t>(text.size()) + 1; limit++) {
      const std::u16string headPart = head(text, limit);
      const std::u16string tailPart = tail(text, limit);
      REQUIRE(text.starts_with(headPart));
      REQUIRE(text.ends_with(tailPart));
      for (const auto &part : {headPart, tailPart}) {
        REQUIRE(lazycode::util::isWellFormed(part));
        REQUIRE(static_cast<int64_t>(part.size()) <= limit);
        REQUIRE(static_cast<int64_t>(part.size()) >=
                std::min<int64_t>(limit, static_cast<int64_t>(text.size())) - 1);
      }
    }
  }
}

TEST_CASE("keeps malformed input that is not at the cut", "[text-boundary]") {
  REQUIRE(head(u"a\xD83D", 2) == u"a\xD83D");
  REQUIRE(head(u"a\xD83D" u"b", 2) == u"a");
  REQUIRE(tail(u"\xDE00" u"a", 2) == u"\xDE00" u"a");
  REQUIRE(tail(u"b\xDE00" u"a", 2) == u"a");
}
