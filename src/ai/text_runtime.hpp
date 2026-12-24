#pragma once

#include <asio.hpp>

#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "ai/loop.hpp"
#include "ai/route/client.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/options.hpp"
#include "ai/text.hpp"
#include "ai/tool.hpp"
#include "util/result.hpp"

// Driving a text request through a client: stream, generate, text and the
// tool-running loop, plus folding a stream into the final result.
namespace lazycode::ai::text_runtime {

using Service = route::client::TextOperations;
using StreamOptions = route::client::StreamOptions;
using EventStream = route::client::EventStream;
using Request = text::Request;

struct LoopInput : text::RequestInput {
  // Called after each step that has tool calls, with every step's response;
  // returning true ends the loop without running them.
  std::function<bool(const std::vector<schema::TextResponse> &)> until;
};

// Sum usage across steps, keeping the latest context size and provider payload.
std::optional<schema::Usage> addUsage(const std::optional<schema::Usage> &total,
                                      const std::optional<schema::Usage> &step);

// Normalize request input, returning an AIError instead of throwing.
lazycode::Result<Request, schema::AIError> prepare(const text::RequestInput &input);

// The failure for a response that is not a complete answer, or nullopt when
// the model finished with `stop`.
std::optional<schema::AIError> incompleteAnswer(const schema::TextResponse &response);

// Run one model call and return its assistant message, usage and finish.
asio::awaitable<lazycode::Result<schema::TextResponse, schema::AIError>> generate(
    const Service &service, const text::RequestInput &input, const StreamOptions &options = {});
asio::awaitable<lazycode::Result<schema::TextResponse, schema::AIError>> generate(
    const Service &service, const Request &request, const StreamOptions &options = {});

// Stream one model call. The finish event carries the assistant message and
// usage.
EventStream stream(const Service &service, const text::RequestInput &input,
                   const StreamOptions &options = {});
EventStream stream(const Service &service, const Request &request,
                   const StreamOptions &options = {});

// Returns the answer text of a complete answer, or fails with Incomplete
// (carrying the partial text) for any other stop. Rejects tools and built
// requests without sending.
asio::awaitable<lazycode::Result<std::string, schema::AIError>> text(
    const Service &service, const text::RequestInput &input, const StreamOptions &options = {});
asio::awaitable<lazycode::Result<std::string, schema::AIError>> text(
    const Service &service, const Request &request, const StreamOptions &options = {});

// Stream model calls, running the model's tool calls between them until a step
// has no client-executed tool calls, hits the output token limit, or `until`
// returns true. Each step is wrapped in step-start and step-finish; one finish
// ends the loop with the final step's reason/message and summed usage.
EventStream loop(const Service &service, const LoopInput &input, const StreamOptions &options = {});

// Every step of a stream folded into one value.
struct Collected {
  schema::AssistantMessage message;
  std::vector<schema::TextResponse> steps;
  std::vector<schema::Message> messages;
  std::optional<schema::Usage> usage;
  schema::FinishDetails finish;
};

// Run a stream from `stream` or `loop` to the end and fold its events into
// the final result.
asio::awaitable<lazycode::Result<Collected, schema::AIError>> collect(EventStream source);

}  // namespace lazycode::ai::text_runtime
