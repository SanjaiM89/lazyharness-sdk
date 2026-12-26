#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/plugin_permission.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::plugin_permission;

TEST_CASE("plugin permission AssertInput requires the request fields and optional agent", "[plugin-permission]") {
  const Json encoded = {
      {"sessionID", "ses_test"},
      {"agent", "build"},
      {"action", "bash"},
      {"resources", {"rm -rf build"}},
      {"save", {"rm -rf *"}},
      {"metadata", {{"reason", "external"}}},
      {"source", {{"type", "tool"}, {"messageID", "msg_1"}, {"id", "part_1"}}},
  };

  const AssertInput input = decodeSync<AssertInput>(encoded);
  CHECK(input.sessionID == "ses_test");
  CHECK(input.agent == std::optional<std::string>("build"));
  CHECK(input.action == "bash");
  CHECK(input.resources == std::vector<std::string>{"rm -rf build"});
  CHECK(input.save == std::optional<std::vector<std::string>>(std::vector<std::string>{"rm -rf *"}));
  REQUIRE(input.metadata.has_value());
  CHECK(input.metadata->at("reason") == "external");
  REQUIRE(input.source.has_value());
  CHECK(input.source->messageID == "msg_1");
  CHECK(input.source->id == "part_1");
  CHECK(encode(input) == encoded);

  const AssertInput minimal = decodeSync<AssertInput>(Json{
      {"sessionID", "ses_test"},
      {"action", "edit"},
      {"resources", {"src/main.cpp"}},
  });
  CHECK_FALSE(minimal.agent.has_value());
  CHECK_FALSE(minimal.save.has_value());
  CHECK_FALSE(minimal.metadata.has_value());
  CHECK_FALSE(minimal.source.has_value());
  const Json minimalJson = encode(minimal);
  CHECK(minimalJson == Json{{"sessionID", "ses_test"},
                            {"action", "edit"},
                            {"resources", {"src/main.cpp"}}});
  CHECK_FALSE(minimalJson.contains("agent"));
  CHECK_FALSE(minimalJson.contains("save"));
  CHECK_FALSE(minimalJson.contains("metadata"));
  CHECK_FALSE(minimalJson.contains("source"));
}

TEST_CASE("plugin permission AssertInput rejects missing fields and malformed values", "[plugin-permission]") {
  const auto missing = decode<AssertInput>(Json{{"sessionID", "ses_test"}, {"action", "edit"}});
  REQUIRE_FALSE(missing.hasValue());
  CHECK(missing.error().issues.front().path == "resources");

  const auto invalidSession =
      decode<AssertInput>(Json{{"sessionID", "not_a_session"}, {"action", "edit"}, {"resources", {"x"}}});
  REQUIRE_FALSE(invalidSession.hasValue());
  CHECK(invalidSession.error().issues.front().path == "sessionID");

  const auto wrongAgent = decode<AssertInput>(
      Json{{"sessionID", "ses_test"}, {"agent", 5}, {"action", "edit"}, {"resources", {"x"}}});
  REQUIRE_FALSE(wrongAgent.hasValue());
  CHECK(wrongAgent.error().issues.front().path == "agent");

  const auto wrongSource = decode<AssertInput>(Json{
      {"sessionID", "ses_test"},
      {"action", "edit"},
      {"resources", {"x"}},
      {"source", {{"type", "other"}}},
  });
  REQUIRE_FALSE(wrongSource.hasValue());
  CHECK(wrongSource.error().issues.front().path == "source.type");
}
