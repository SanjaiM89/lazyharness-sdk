#include <catch2/catch_test_macros.hpp>

#include <type_traits>

#include "protocol/groups/session.hpp"
#include "schema/session.hpp"

using namespace lazycode::protocol;
using namespace lazycode::protocol::groups;

TEST_CASE("SessionsCursor remains the canonical session list cursor", "[protocol-session]") {
  REQUIRE(std::is_same_v<SessionsCursor, lazycode::schema::session::ListCursor>);
}

TEST_CASE("the session group covers the upstream route surface", "[protocol-session]") {
  const Group group = makeSessionGroup();
  REQUIRE(group.name == "server.session");
  REQUIRE(group.routes.size() == 46);
  REQUIRE(group.routes.front().path == "/api/session");
  REQUIRE(group.routes.front().method == Method::get);
}
