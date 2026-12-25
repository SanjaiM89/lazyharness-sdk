#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/session_message.hpp"
#include "util/live_tool_metadata.hpp"

using namespace lazycode::schema;
using namespace lazycode::util::live_tool_metadata;

namespace {

session_message::ID id() { return "msg_live_tool_metadata_test"; }

session_message::Info message(session_message::ToolState state) {
  return session_message::Assistant{
      .base = {.id = id(), .metadata = std::nullopt, .time = {.created = 0}},
      .agent = "build",
      .model = model::Ref{"model", "provider", std::nullopt},
      .credentialID = std::nullopt,
      .content = {session_message::AssistantTool{
          .id = "call_1",
          .name = "execute",
          .executed = std::nullopt,
          .native = std::nullopt,
          .state = std::move(state),
          .time = {.created = 0},
      }},
      .snapshot = std::nullopt,
      .finish = std::nullopt,
      .rawFinish = std::nullopt,
      .native = std::nullopt,
      .cost = std::nullopt,
      .tokens = std::nullopt,
      .error = std::nullopt,
      .retry = std::nullopt,
      .time = {.created = 0},
  };
}

const session_message::AssistantTool &toolPart(const session_message::Info &value) {
  return std::get<session_message::AssistantTool>(std::get<session_message::Assistant>(value).content[0]);
}

}  // namespace

TEST_CASE("adds progress to running tool parts until the call settles", "[live-tool-metadata]") {
  const auto running = message(session_message::ToolStateRunning{.input = {}, .metadata = {}, .data = std::nullopt});
  const auto completed = message(session_message::ToolStateCompleted{
      .input = {},
      .content = {tool::TextContent{"done"}},
      .metadata = std::nullopt,
  });
  const session_message::Metadata progress{{"background", true}, {"toolCalls", Json::array()}};
  set(id(), "call_1", progress);
  {
    const auto overlaid = overlay(running);
    const auto &state = std::get<session_message::ToolStateRunning>(toolPart(overlaid).state);
    REQUIRE(state.metadata == progress);
  }
  REQUIRE(overlay(completed) == completed);

  clear(id(), "call_1");
  REQUIRE(overlay(running) == running);
}

TEST_CASE("merges live progress over existing running metadata", "[live-tool-metadata]") {
  const auto running = message(session_message::ToolStateRunning{
      .input = {},
      .metadata = {{"keep", 1}, {"replace", 1}},
      .data = std::nullopt,
  });
  set(id(), "call_1", session_message::Metadata{{"replace", 2}, {"add", 3}});
  const auto overlaid = overlay(running);
  const auto &state = std::get<session_message::ToolStateRunning>(toolPart(overlaid).state);
  REQUIRE(state.metadata == session_message::Metadata{{"add", 3}, {"keep", 1}, {"replace", 2}});

  clear(id());
  REQUIRE(overlay(running) == running);
  set(id(), "other", session_message::Metadata{{"x", true}});
  clear(id(), "call_1");
  REQUIRE(overlay(running) == running);
  clear(id());
}
