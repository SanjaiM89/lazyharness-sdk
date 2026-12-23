#include <catch2/catch_test_macros.hpp>

#include "protocol/groups/event.hpp"

using namespace lazycode::protocol::groups;
using lazycode::schema::Json;

TEST_CASE("classifies public events by type", "[protocol-event]") {
  REQUIRE(isOpenCodeEvent("server.connected"));
  REQUIRE(isOpenCodeEvent("mcp.status.changed"));
  REQUIRE(isOpenCodeEvent("mcp.resources.changed"));
  REQUIRE(!isOpenCodeEvent("mcp.tools.changed"));
  REQUIRE(!isOpenCodeEvent("acme.updated"));
}

TEST_CASE("keeps public event runtime values within the encoded contract", "[protocol-event]") {
  // Upstream checks this at the type level; here the same payload must
  // round-trip through the union codec.
  const Json payload{{"id", "evt_1"},
                     {"created", 1.0},
                     {"type", "server.connected"},
                     {"data", Json{{"stream", "stream_1"}}}};
  const auto decoded = decodeOpenCodeEvent(payload);
  REQUIRE(decoded);
  REQUIRE(encodeOpenCodeEvent(*decoded) == payload);

  const Json rpc{{"id", "evt_2"},
                 {"created", 2.0},
                 {"type", "rpc.plugin.ping"},
                 {"location", Json{{"directory", "/tmp/x"}}},
                 {"data", Json{{"pong", true}}}};
  const auto decodedRpc = decodeOpenCodeEvent(rpc);
  REQUIRE(decodedRpc);
  REQUIRE(encodeOpenCodeEvent(*decodedRpc) == rpc);

  REQUIRE(!decodeOpenCodeEvent(Json{{"id", "evt_3"}, {"created", 3.0}, {"type", "acme.updated"}}));
}
