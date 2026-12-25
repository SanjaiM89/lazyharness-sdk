#pragma once

#include <asio.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "ai/claude_agent/tools/result.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::tools::pending {

// Coordinates the PreToolUse tool ID with the matching MCP tools/call request: Claude's hook announces the ID and
// tool name before its MCP server invokes the tool, and the session resolves that call with OpenCode's result.
class Pending {
 public:
  Pending();

  void expect(const std::string &id, const std::string &name);
  void before(const std::string &id, const std::string &name);
  // Waits for resolve() (or clear()) and returns the MCP CallToolResult. Throws when Claude invokes a tool without
  // its PreToolUse ID or with a name that does not match the announcement.
  asio::awaitable<schema::Json> call(std::string name);
  void resolve(const std::string &id, result::Result value);
  // Returns and forgets the PostToolUse content replacement for the call, if it produced one.
  std::optional<std::vector<schema::Json>> after(const std::string &id);
  // Call only after interrupt-and-drain; resolving these handlers earlier can start another model call.
  void clear();

 private:
  struct Impl;
  std::shared_ptr<Impl> impl_;
};

Pending make();

}  // namespace lazycode::ai::claude_agent::tools::pending
