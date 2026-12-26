#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <asio.hpp>

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "ai/claude_agent/tools/names.hpp"
#include "ai/claude_agent/tools/pending.hpp"
#include "ai/claude_agent/tools/server.hpp"
#include "ai/schema/tools.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"

using namespace lazycode::ai::claude_agent::tools;
using lazycode::schema::Json;

namespace {

lazycode::ai::schema::ToolDefinition toolDefinition(std::string name, std::string description,
                                          Json inputSchema = Json{{"type", "object"}}) {
  lazycode::ai::schema::ToolDefinition definition;
  definition.type = "tool";
  definition.name = std::move(name);
  definition.description = std::move(description);
  definition.inputSchema = std::move(inputSchema);
  return definition;
}

}  // namespace

TEST_CASE("Claude tool server advertises shortened names and Anthropic metadata", "[claude-agent-tool-server]") {
  REQUIRE(server::info() == Json{{"name", "opencode"}, {"version", "1.0.0"}});
  REQUIRE(server::capabilities() == Json{{"tools", Json::object()}});

  const std::string longName = "resource_" + std::string(60, 'x');
  const std::vector<lazycode::ai::schema::ToolDefinition> tools = {
      toolDefinition("read", "Read a file", Json{{"type", "object"}, {"properties", Json::object()}}),
      toolDefinition(longName, "Long tool", Json{{"type", "string"}}),
  };
  const auto listed = server::list(tools);
  REQUIRE(listed.contains("tools"));
  const auto &entries = listed["tools"];
  REQUIRE(entries.is_array());
  REQUIRE(entries.size() == 2);

  REQUIRE(entries[0] == Json{{"name", "read"},
                             {"description", "Read a file"},
                             {"inputSchema", Json{{"type", "object"}, {"properties", Json::object()}}},
                             {"annotations", Json{{"readOnlyHint", false}}},
                             {"_meta", Json{{"anthropic/alwaysLoad", true},
                                            {"anthropic/maxResultSizeChars", 500000}}}});

  const auto &shortened = entries[1];
  REQUIRE(shortened["name"] != Json(longName));
  REQUIRE((std::string(lazycode::ai::claude_agent::tools::names::PREFIX) + shortened["name"].get<std::string>()).size() <= 64);
  REQUIRE(shortened["description"] == Json("Long tool"));
  REQUIRE(shortened["inputSchema"] == Json{{"type", "string"}});
}

TEST_CASE("Claude tool server dispatches registered calls and rejects unregistered tools",
          "[claude-agent-tool-server]") {
  const std::vector<lazycode::ai::schema::ToolDefinition> tools = {toolDefinition("read", "Read a file")};
  auto pendingCalls = pending::make();
  pendingCalls.before("call_1", "mcp__opencode__read");

  asio::io_context context;
  auto future = asio::co_spawn(context, server::call(tools, pendingCalls, "read"), asio::use_future);
  asio::post(context, [&pendingCalls] {
    result::Result value;
    value.mcp = Json{{"isError", false},
                     {"content", Json::array({Json{{"type", "text"}, {"text", "ok"}}})}};
    pendingCalls.resolve("call_1", value);
  });
  context.run();

  REQUIRE(future.get() ==
          Json{{"isError", false}, {"content", Json::array({Json{{"type", "text"}, {"text", "ok"}}})}});

  REQUIRE_THROWS_WITH(runAwaitable(server::call(tools, pendingCalls, "Bash")),
                      "Claude Code called an unregistered OpenCode tool: mcp__opencode__Bash");
  REQUIRE_THROWS_WITH(runAwaitable(server::call(tools, pendingCalls, "mcp__opencode__read")),
                      "Claude Code called an unregistered OpenCode tool: mcp__opencode__mcp__opencode__read");
}
