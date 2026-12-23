#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "schema/legacy_event.hpp"
#include "schema/permission_v1.hpp"
#include "schema/project.hpp"
#include "schema/session_v1.hpp"

using namespace lazycode::schema;

TEST_CASE("owns all SessionV1 definitions", "[legacy-event]") {
  std::vector<std::string> types;
  int durable = 0;
  for (const auto &definition : session_v1::events::Definitions()) {
    types.push_back(definition.type());
    if (definition.isDurable()) {
      ++durable;
      REQUIRE(definition.durable()->aggregate == "sessionID");
      REQUIRE(definition.durable()->version == 1);
    }
  }
  REQUIRE(types == std::vector<std::string>{"session.created",
                                            "session.updated",
                                            "session.deleted",
                                            "message.updated",
                                            "message.removed",
                                            "message.part.updated",
                                            "message.part.removed",
                                            "message.part.delta",
                                            "session.diff",
                                            "session.error"});
  REQUIRE(durable == 7);
}

TEST_CASE("owns the legacy transient public definitions", "[legacy-event]") {
  const std::vector<std::string> types = {
      session_v1::PartDelta().type(),       session_v1::Diff().type(),          session_v1::Error().type(),
      permission_v1::events::Asked().type(), permission_v1::events::Replied().type(), project::events::Updated().type(),
      legacy_event_v1::CommandExecuted().type(),
  };
  REQUIRE(types == std::vector<std::string>{"message.part.delta",
                                            "session.diff",
                                            "session.error",
                                            "permission.asked",
                                            "permission.replied",
                                            "project.updated",
                                            "command.executed"});
}
