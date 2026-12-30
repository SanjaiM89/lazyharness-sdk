#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <variant>

#include "server/location.hpp"

using namespace lazycode;
using namespace lazycode::server::location;

namespace {

schema::location::Info locationInfo() {
  return schema::location::Info{
      "/projects/demo",
      std::nullopt,
      schema::location::ProjectRef{"prj_demo", "/projects/demo", "/canonical/demo"},
  };
}

}  // namespace

TEST_CASE("location errors and response envelopes preserve location fields", "[location]") {
  const protocol::LocationNotFoundError error = locationError(DirectoryNotFound{"/missing/dir"});
  REQUIRE(error.location.directory == "/missing/dir");
  REQUIRE(error.message == "Location not found: /missing/dir");

  const auto envelope = response(locationInfo(), schema::Json{{"ok", true}});
  REQUIRE(envelope.location.directory == "/projects/demo");
  REQUIRE(envelope.location.project.id == "prj_demo");
  REQUIRE(envelope.location.project.canonical == "/canonical/demo");
  REQUIRE(envelope.data == schema::Json{{"ok", true}});
}

TEST_CASE("location request refs choose query, header and fallback in order", "[location]") {
  const Request queryOnly{"/api/session?location[directory]=%2Fquery%2Fdir", {}};
  const auto fromQuery = requestRef(queryOnly, "/fallback");
  REQUIRE(fromQuery.directory == "/query/dir");
  REQUIRE_FALSE(fromQuery.workspaceID.has_value());

  const Request absoluteQuery{"http://localhost:4096/api/session?location%5Bdirectory%5D=%2Fabs+dir", {}};
  REQUIRE(requestRef(absoluteQuery, "/fallback").directory == "/abs dir");

  const Request queryBeatsHeader{
      "/api/session?location[directory]=/query",
      {{"x-opencode-directory", "%2Fheader"}},
  };
  REQUIRE(requestRef(queryBeatsHeader, "/fallback").directory == "/query");

  const Request headerOnly{
      "/api/session",
      {{"x-opencode-directory", "%2Ftmp%2Fproject%20one"}},
  };
  REQUIRE(requestRef(headerOnly, "/fallback").directory == "/tmp/project one");

  const Request malformedHeader{
      "/api/session",
      {{"x-opencode-directory", "%E0%A4%A"}},
  };
  REQUIRE(requestRef(malformedHeader, "/fallback").directory == "%E0%A4%A");

  const Request invalidUtf8Header{
      "/api/session",
      {{"x-opencode-directory", "%C0%AF"}},
  };
  REQUIRE(requestRef(invalidUtf8Header, "/fallback").directory == "%C0%AF");

  const Request emptyQueryAndHeader{
      "/api/session?location[directory]=",
      {{"x-opencode-directory", ""}},
  };
  REQUIRE(requestRef(emptyQueryAndHeader, "/fallback").directory == "/fallback");

  REQUIRE(requestRef(Request{"/api/session", {}}, "/fallback").directory == "/fallback");
  REQUIRE_FALSE(currentDirectory().empty());
}

TEST_CASE("location session info validates IDs and maps missing sessions", "[location]") {
  schema::session::Info stored;
  stored.id = "ses_demo";

  int lookups = 0;
  const SessionLookup sessions = [&](const std::string &id) -> std::optional<schema::session::Info> {
    ++lookups;
    if (id == stored.id) return stored;
    return std::nullopt;
  };

  const auto found = sessionInfo(sessions, schema::Json("ses_demo"));
  REQUIRE(std::holds_alternative<schema::session::Info>(found));
  REQUIRE(std::get<schema::session::Info>(found).id == "ses_demo");
  REQUIRE(lookups == 1);

  const auto missing = sessionInfo(sessions, schema::Json("ses_absent"));
  REQUIRE(std::holds_alternative<protocol::SessionNotFoundError>(missing));
  REQUIRE(std::get<protocol::SessionNotFoundError>(missing) ==
          protocol::SessionNotFoundError{"ses_absent", "Session not found: ses_absent"});
  REQUIRE(lookups == 2);

  const protocol::InvalidRequestError expected{"Invalid session ID", std::nullopt, "sessionID"};
  const auto wrongPrefix = sessionInfo(sessions, schema::Json("msg_demo"));
  REQUIRE(std::holds_alternative<protocol::InvalidRequestError>(wrongPrefix));
  REQUIRE(std::get<protocol::InvalidRequestError>(wrongPrefix) == expected);

  const auto nonString = sessionInfo(sessions, schema::Json(42));
  REQUIRE(std::holds_alternative<protocol::InvalidRequestError>(nonString));
  REQUIRE(std::get<protocol::InvalidRequestError>(nonString) == expected);

  const auto absent = sessionInfo(sessions, schema::Json(nullptr));
  REQUIRE(std::holds_alternative<protocol::InvalidRequestError>(absent));
  REQUIRE(std::get<protocol::InvalidRequestError>(absent) == expected);
  REQUIRE(lookups == 2);
}
