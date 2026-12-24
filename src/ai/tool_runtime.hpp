#pragma once

#include <asio.hpp>

#include <optional>
#include <string>
#include <vector>

#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/tools.hpp"
#include "ai/tool.hpp"
#include "util/result.hpp"

// The tool runtime: dispatch one canonical tool call and run a step's pending
// calls concurrently with results in call order.
namespace lazycode::ai::tool_runtime {

struct DispatchResult {
  schema::ToolResultValue result;
  std::vector<schema::StreamEvent> events;
};

// A call the loop answers after a step. With `error`, it is not run and the
// model gets that back.
struct PendingCall {
  schema::ToolCallPart call;
  std::optional<std::string> error;
};

// Executes one canonical tool call without owning provider IO or continuation.
// Calls the model got wrong, or executions that fail with ToolFailure, become
// error results; a value that breaks the tool's output schema returns an
// InvalidOutput AIError instead.
asio::awaitable<lazycode::Result<DispatchResult, schema::AIError>> dispatch(
    const std::vector<tool::Tool> &tools, const schema::ToolCallPart &call);

// Runs a step's pending calls concurrently and returns their results in call
// order. Pending calls carrying an error are answered without running a tool.
asio::awaitable<lazycode::Result<std::vector<DispatchResult>, schema::AIError>> runTools(
    const std::vector<tool::Tool> &tools, const std::vector<PendingCall> &calls);

}  // namespace lazycode::ai::tool_runtime
