#pragma once

#include <optional>
#include <string>
#include <vector>

#include "ai/schema/events.hpp"
#include "ai/schema/tools.hpp"

// The tool runtime's public shapes: one dispatched call's outcome and a call
// the loop answers. `dispatch`/`runTools` arrive with the tool layer.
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

}  // namespace lazycode::ai::tool_runtime
