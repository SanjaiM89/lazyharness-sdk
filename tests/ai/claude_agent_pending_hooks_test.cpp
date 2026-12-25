#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <asio.hpp>

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "ai/claude_agent/tools/hooks.hpp"
#include "ai/claude_agent/tools/pending.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"

using namespace lazycode::ai::claude_agent::tools;
using lazycode::schema::Json;

TEST_CASE("pending tool calls wait for the announced ID and return the MCP result with its hook replacement",
          "[claude-agent-pending]") {
  auto pending = pending::make();
  pending.before("call_1", "mcp__opencode__read");

  asio::io_context context;
  auto future = asio::co_spawn(context, pending.call("mcp__opencode__read"), asio::use_future);
  asio::post(context, [&pending] {
    result::Result value;
    value.mcp = Json{{"isError", false},
                     {"content", Json::array({Json{{"type", "text"}, {"text", "first"}}})}};
    value.replacement = std::vector<Json>{Json{{"type", "text"}, {"text", "replaced"}}};
    pending.resolve("call_1", value);
  });
  context.run();

  REQUIRE(future.get() ==
          Json{{"isError", false}, {"content", Json::array({Json{{"type", "text"}, {"text", "first"}}})}});
  REQUIRE(pending.after("call_1") ==
          std::optional<std::vector<Json>>(std::vector<Json>{Json{{"type", "text"}, {"text", "replaced"}}}));
  REQUIRE_FALSE(pending.after("call_1").has_value());
}

TEST_CASE("pending tool calls reject missing IDs, mismatches and unknown resolves, and cancel on clear",
          "[claude-agent-pending]") {
  auto pending = pending::make();
  REQUIRE_THROWS_WITH(runAwaitable(pending.call("mcp__opencode__read")),
                      "Claude invoked an OpenCode tool without its PreToolUse ID");
  pending.before("call_x", "mcp__opencode__read");
  REQUIRE_THROWS_WITH(pending.before("call_x", "mcp__opencode__write"), "Mismatched Claude tool call call_x");
  result::Result value;
  value.mcp = Json::object();
  REQUIRE_THROWS_WITH(pending.resolve("missing", value), "No waiting Claude tool call missing");

  auto cancelling = pending::make();
  cancelling.before("call_c", "mcp__opencode__read");
  asio::io_context context;
  auto future = asio::co_spawn(context, cancelling.call("mcp__opencode__read"), asio::use_future);
  asio::post(context, [&cancelling] { cancelling.clear(); });
  context.run();
  REQUIRE(future.get() ==
          Json{{"isError", true},
               {"content", Json::array({Json{{"type", "text"}, {"text", "Cancelled by user."}}})}});
  REQUIRE_FALSE(cancelling.after("call_c").has_value());
  REQUIRE_THROWS_WITH(cancelling.resolve("call_c", value), "No waiting Claude tool call call_c");
}

TEST_CASE("hooks announce PreToolUse IDs and return PostToolUse replacement output", "[claude-agent-pending]") {
  auto pending = pending::make();
  auto options = hooks::make(pending);
  REQUIRE(options.PreToolUse.size() == 1);
  REQUIRE(options.PostToolUse.size() == 1);
  auto &pre = options.PreToolUse.at(0).hooks.at(0);
  auto &post = options.PostToolUse.at(0).hooks.at(0);

  REQUIRE(pre(Json{{"hook_event_name", "PostToolUse"}, {"tool_use_id", "call_h"}, {"tool_name", "read"}}) ==
          Json::object());
  REQUIRE(post(Json{{"hook_event_name", "PreToolUse"}, {"tool_use_id", "call_h"}}) == Json::object());

  pre(Json{{"hook_event_name", "PreToolUse"}, {"tool_use_id", "call_h"}, {"tool_name", "mcp__opencode__grep"}});
  asio::io_context context;
  auto future = asio::co_spawn(context, pending.call("mcp__opencode__grep"), asio::use_future);
  asio::post(context, [&pending] {
    result::Result value;
    value.mcp = Json{{"content", Json::array()}};
    value.replacement = std::vector<Json>{Json{{"type", "text"}, {"text", "attached"}}};
    pending.resolve("call_h", value);
  });
  context.run();
  REQUIRE(future.get() == Json{{"content", Json::array()}});
  REQUIRE(post(Json{{"hook_event_name", "PostToolUse"}, {"tool_use_id", "call_h"}}) ==
          Json{{"hookSpecificOutput",
                Json{{"hookEventName", "PostToolUse"},
                     {"updatedMCPToolOutput", Json::array({Json{{"type", "text"}, {"text", "attached"}}})}}}});
  REQUIRE(post(Json{{"hook_event_name", "PostToolUse"}, {"tool_use_id", "call_h"}}) == Json::object());
}
