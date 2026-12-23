#include <catch2/catch_test_macros.hpp>

#include "schema/session.hpp"

using namespace lazycode::schema;
namespace sess = lazycode::schema::session;

TEST_CASE("Session.Info round-trips minimal and full shapes", "[session]") {
  const Json minimal = {{"id", "ses_test"},
                        {"projectID", "global"},
                        {"cost", 0},
                        {"tokens", {{"input", 0}, {"output", 0}, {"reasoning", 0}, {"cache", {{"read", 0}, {"write", 0}}}}},
                        {"time", {{"created", 0}, {"updated", 0}}},
                        {"location", {{"directory", "/project"}}}};
  const auto decoded = decode<sess::Info>(minimal);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == minimal);
  REQUIRE_FALSE(encode(decoded.value()).contains("title"));

  Json full = minimal;
  full["id"] = "ses_full";
  full["parentID"] = "ses_parent";
  full["title"] = "Titled";
  full["outcome"] = "succeeded";
  full["fork"] = {{"sessionID", "ses_origin"}, {"boundary", {{"type", "through"}, {"messageID", "msg_1"}}}};
  full["time"]["idle"] = 5;
  full["permissions"] = Json::array({Json{{"action", "read"}, {"resource", "*"}, {"effect", "allow"}}});
  const auto decodedFull = decode<sess::Info>(full);
  REQUIRE(decodedFull.hasValue());
  REQUIRE(encode(decodedFull.value()) == full);
}

TEST_CASE("Session.Info rejects a malformed session id", "[session]") {
  Json value = {{"id", "nope"},
                {"projectID", "global"},
                {"cost", 0},
                {"tokens", {{"input", 0}, {"output", 0}, {"reasoning", 0}, {"cache", {{"read", 0}, {"write", 0}}}}},
                {"time", {{"created", 0}, {"updated", 0}}},
                {"location", {{"directory", "/project"}}}};
  REQUIRE_FALSE(decode<sess::Info>(value).hasValue());
}

TEST_CASE("Session.ListAnchor round-trips and rejects bad directions", "[session]") {
  const Json value = {{"id", "ses_test"}, {"time", 1}, {"direction", "next"}};
  const auto decoded = decode<sess::ListAnchor>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(encode(decoded.value()) == value);
  Json bad = value;
  bad["direction"] = "sideways";
  REQUIRE_FALSE(decode<sess::ListAnchor>(bad).hasValue());
}

TEST_CASE("Session.ListFilter decodes the string query transforms", "[session]") {
  const Json value = {{"order", "desc"}, {"parentID", "null"}, {"archived", "true"}, {"directory", "/project"}};
  const auto decoded = decode<sess::ListFilter>(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value().filter.archived == std::optional<bool>(true));
  REQUIRE(decoded.value().filter.parentID.has_value());
  REQUIRE_FALSE(decoded.value().filter.parentID->has_value());
  REQUIRE(encode(decoded.value()) == value);

  Json bad = value;
  bad["archived"] = "yes";
  REQUIRE_FALSE(decode<sess::ListFilter>(bad).hasValue());
  bad = value;
  bad["parentID"] = "ses_root";
  const auto child = decode<sess::ListFilter>(bad);
  REQUIRE(child.hasValue());
  REQUIRE(*child.value().filter.parentID == std::optional<sess::ID>("ses_root"));
}

TEST_CASE("round trips without Node globals", "[session-cursor]") {
  sess::ListCursorInput input = sess::ListCursorPlain{
      .filter = {.order = session_asset::Order::desc, .search = "protocol"},
      .anchor = {.id = "ses_test", .time = 1, .direction = sess::Direction::next},
  };
  const auto cursor = sess::makeListCursor(input);
  const auto parsed = sess::parseListCursor(cursor);
  REQUIRE(parsed.hasValue());
  REQUIRE(parsed.value() == input);

  sess::ListCursorInput directory = sess::ListCursorDirectory{
      .filter = {},
      .directory = "/project",
      .anchor = {.id = "ses_test", .time = 2, .direction = sess::Direction::previous},
  };
  const auto parsedDirectory = sess::parseListCursor(sess::makeListCursor(directory));
  REQUIRE(parsedDirectory.hasValue());
  REQUIRE(parsedDirectory.value() == directory);

  REQUIRE_FALSE(sess::parseListCursor("!!!").hasValue());
  REQUIRE(sess::parseListCursor("!!!").error() == "Invalid cursor");
  REQUIRE_FALSE(sess::parseListCursor(sess::makeListCursor(input) + "x").hasValue());
}
