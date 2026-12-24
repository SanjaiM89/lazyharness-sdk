#pragma once

#include <asio.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ai/route/client.hpp"
#include "ai/schema/errors.hpp"
#include "ai/schema/events.hpp"
#include "ai/schema/messages.hpp"
#include "util/stream.hpp"

// A scripted text client for tests: recorded requests, queued responses,
// fallbacks, request-arrival waits and gates. An event response is a list of
// stream events, optionally followed by an error or an endless wait.
namespace lazycode::ai::testing {

using Request = route::Request;
using EventStream = route::client::EventStream;
using StreamOptions = route::client::StreamOptions;

struct Response {
  std::vector<schema::StreamEvent> events;
  std::optional<schema::AIError> error;
  bool hang = false;
};

struct Options {
  std::function<Request(const Request &)> transformRequest;
  std::optional<Response> fallback;
};

struct CompleteOptions {
  schema::FinishReason reason = schema::FinishReason::stop;
  std::optional<std::string> detail;
  std::optional<std::string> raw;
  std::optional<schema::Usage> usage;
  std::optional<schema::NativeMetadata> native;
};

Response complete(const CompleteOptions &options, std::vector<schema::StreamEvent> events = {});
Response stop(std::vector<schema::StreamEvent> events = {});
Response toolCalls(std::vector<schema::StreamEvent> events = {});
Response text(const std::string &value, const std::string &id);
Response textWithUsage(const std::string &value, const std::string &id, double inputTokens);
Response toolCall(const std::string &id, const std::string &name, const schema::Json &input);
Response failAfter(schema::AIError error, std::vector<schema::StreamEvent> events = {});
Response hangAfter(std::vector<schema::StreamEvent> events = {});

struct Gate {
  struct State;
  std::shared_ptr<State> state;

  // Waits for the next request to reach the gate.
  asio::awaitable<void> started() const;
  // Releases every request waiting on the gate (and clears it as active).
  asio::awaitable<void> release() const;
};

class TestLLM {
 public:
  explicit TestLLM(Options options = {});

  // Snapshot of requests observed at execution time.
  std::vector<Request> requests() const;

  // Queue responses ahead of the fallback.
  template <class... Responses>
  void push(Responses &&... responses) {
    (pushOne(std::forward<Responses>(responses)), ...);
  }
  // Replace the fallback with a fixed response without touching the queue.
  void always(Response response);
  // Answer requests after the queue is exhausted; gets the original request.
  void serve(std::function<Response(const Request &)> responder);

  // Waits for request arrivals, not output or completion.
  asio::awaitable<void> wait(size_t count);

  // A gate that holds requests reaching the client until released.
  Gate gate();

  EventStream stream(const Request &request, const StreamOptions &options = {}) const;
  route::client::TextOperations operations() const;

  // Convenience: generate over the scripted stream.
  asio::awaitable<lazycode::Result<schema::TextResponse, schema::AIError>> generate(
      const Request &request, const StreamOptions &options = {}) const;

 private:
  explicit TestLLM(std::shared_ptr<struct Impl> impl);
  void pushOne(Response response);
  std::shared_ptr<struct Impl> impl_;
};

}  // namespace lazycode::ai::testing
