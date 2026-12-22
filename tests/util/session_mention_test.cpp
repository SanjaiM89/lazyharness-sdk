#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "util/session_mention.hpp"

using namespace lazycode::util;

namespace {

const std::string id = "ses_0123456789abcdefghijklmnop";

}  // namespace

TEST_CASE("session tokens round-trip independently of the title", "[session-mention]") {
  REQUIRE(serializeSessionMention({id}) == "@session:" + id);
  REQUIRE(parseSessionMention("@session:" + id) == std::optional<SessionMention>(SessionMention{id}));
  REQUIRE(parseSessionMention(id) == std::optional<SessionMention>(SessionMention{id}));
  std::vector<std::string> ids;
  for (const auto &match : sessionMentions("See @session:" + id + ", then " + id + ".")) ids.push_back(match.id);
  REQUIRE(ids == std::vector<std::string>{id, id});
}

TEST_CASE("does not parse malformed or embedded IDs", "[session-mention]") {
  const std::vector<std::string> inputs = {"ses_123", "@session:" + id + "extra", "x" + id, id + "/path",
                                          "https://host/" + id, "@other:" + id, id + "_x"};
  for (const auto &text : inputs) {
    REQUIRE_FALSE(parseSessionMention(text).has_value());
    REQUIRE(sessionMentions(text).empty());
  }
}

TEST_CASE("parseSessionID accepts raw IDs, mentions, whitespace-padded IDs, and rejects non-IDs",
          "[session-mention]") {
  REQUIRE(parseSessionID(id) == std::optional<std::string>(id));
  REQUIRE(parseSessionID("  " + id + "  ") == std::optional<std::string>(id));
  REQUIRE(parseSessionID("@session:" + id) == std::optional<std::string>(id));
  REQUIRE(parseSessionID("ses_12345678901234567") == std::optional<std::string>("ses_12345678901234567"));
  REQUIRE_FALSE(parseSessionID("ses_short").has_value());
  REQUIRE_FALSE(parseSessionID("ses_with spaces in the middle").has_value());
  REQUIRE_FALSE(parseSessionID("hello").has_value());
}
