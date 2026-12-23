#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/tool_runtime.hpp"

// The agent loop's step bookkeeping: which calls to answer, the messages a step
// appends, the next request, and usage totals. Driving the loop itself arrives
// with the AI service.
namespace lazycode::ai::loop {

// Client calls to answer after a step. A call whose input was not valid JSON
// carries the error the model gets back, so it can retry. None are left when
// the step hits the output token limit, which may have cut its calls off.
std::vector<tool_runtime::PendingCall> pendingCalls(const schema::TextResponse &response,
                                                    const std::vector<schema::ToolInputError> &invalid);

// The step's assistant message, with the replayed calls for invalid input.
schema::AssistantMessage stepAssistant(const schema::TextResponse &response,
                                       const std::vector<tool_runtime::PendingCall> &calls);

// The step's assistant message followed by one tool message per call, in call
// order.
std::vector<schema::Message> stepMessages(const schema::TextResponse &response,
                                          const std::vector<tool_runtime::PendingCall> &calls,
                                          const std::vector<tool_runtime::DispatchResult> &results);

// The request for the step after `response`, with its messages and tool
// results appended. A caller's forced `toolChoice` applies to the first step
// only.
template <class Model>
schema::LLMRequest<Model> nextRequest(const schema::LLMRequest<Model> &request,
                                      const schema::TextResponse &response,
                                      const std::vector<tool_runtime::PendingCall> &calls,
                                      const std::vector<tool_runtime::DispatchResult> &results) {
  schema::LLMRequest<Model> next = request;
  if (request.toolChoice && (request.toolChoice->type == "required" || request.toolChoice->type == "tool")) {
    next.toolChoice = schema::ToolChoice{"auto", std::nullopt, request.toolChoice->disableParallelToolUse};
  }
  for (auto &message : stepMessages(response, calls, results)) next.messages.push_back(std::move(message));
  return next;
}

// Sum usage across steps: counts add, the latest context size and provider
// payload win, and cost is the host's charge only when every step's is.
std::optional<schema::Usage> addUsage(const std::optional<schema::Usage> &total,
                                      const std::optional<schema::Usage> &step);

}  // namespace lazycode::ai::loop
