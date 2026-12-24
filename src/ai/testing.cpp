#include "ai/testing.hpp"

#include <deque>
#include <stdexcept>
#include <utility>

#include "schema/codec.hpp"

namespace lazycode::ai::testing {
namespace {

schema::StreamEvent textStartEvent(const std::string &id) {
  schema::TextStart event;
  event.id = id;
  return schema::stream_event::textStart(std::move(event));
}

schema::StreamEvent textDeltaEvent(const std::string &value, const std::string &id) {
  schema::TextDelta event;
  event.id = id;
  event.text = value;
  return schema::stream_event::textDelta(std::move(event));
}

schema::StreamEvent textEndEvent(const std::string &id) {
  schema::TextEnd event;
  event.id = id;
  return schema::stream_event::textEnd(std::move(event));
}

std::vector<schema::StreamEvent> textEvents(const std::string &value, const std::string &id) {
  return {textStartEvent(id), textDeltaEvent(value, id), textEndEvent(id)};
}

struct ArrivalWaiter {
  explicit ArrivalWaiter(const asio::any_io_executor &executor, size_t target) : target(target), timer(executor) {
    timer.expires_at(asio::steady_timer::time_point::max());
  }
  size_t target;
  asio::steady_timer timer;
};

struct GateWaiter {
  explicit GateWaiter(const asio::any_io_executor &executor) : timer(executor) {
    timer.expires_at(asio::steady_timer::time_point::max());
  }
  asio::steady_timer timer;
};

void notifyGate(const std::shared_ptr<Gate::State> &state);

}  // namespace

struct Gate::State {
  size_t entered = 0;
  size_t consumed = 0;
  bool released = false;
  std::vector<std::weak_ptr<GateWaiter>> waiters;
  std::function<void()> onRelease;
};

namespace {

void notifyGate(const std::shared_ptr<Gate::State> &state) {
  for (auto &weak : state->waiters) {
    if (auto waiter = weak.lock()) waiter->timer.cancel();
  }
}

asio::awaitable<void> waitGateChange(const std::shared_ptr<Gate::State> &state) {
  auto executor = co_await asio::this_coro::executor;
  auto waiter = std::make_shared<GateWaiter>(executor);
  state->waiters.push_back(waiter);
  std::error_code ignored;
  co_await waiter->timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
}

asio::awaitable<void> enterGate(const std::shared_ptr<Gate::State> &state) {
  state->entered += 1;
  notifyGate(state);
  while (!state->released) co_await waitGateChange(state);
}

}  // namespace

struct Impl {
  explicit Impl(Options options) : options(std::move(options)) {
    if (this->options.fallback) constant = *this->options.fallback;
  }

  Options options;
  std::vector<Request> requests;
  std::deque<Response> responses;
  std::optional<Response> constant;
  std::function<Response(const Request &)> responder;
  std::vector<std::weak_ptr<ArrivalWaiter>> arrivalWaiters;
  std::shared_ptr<Gate::State> activeGate;
};

asio::awaitable<void> Gate::started() const {
  while (true) {
    if (state->consumed < state->entered) {
      state->consumed += 1;
      co_return;
    }
    co_await waitGateChange(state);
  }
}

asio::awaitable<void> Gate::release() const {
  if (!state->released) state->released = true;
  if (state->onRelease) state->onRelease();
  notifyGate(state);
  co_return;
}

Response complete(const CompleteOptions &options, std::vector<schema::StreamEvent> events) {
  schema::Finish finish;
  finish.reason = options.reason;
  finish.detail = options.detail;
  finish.raw = options.raw;
  finish.usage = options.usage;
  finish.native = options.native;
  events.push_back(schema::stream_event::finish(std::move(finish)));
  return Response{std::move(events), std::nullopt, false};
}

Response stop(std::vector<schema::StreamEvent> events) {
  return complete(CompleteOptions{schema::FinishReason::stop, std::nullopt, std::nullopt, std::nullopt,
                                  std::nullopt},
                  std::move(events));
}

Response toolCalls(std::vector<schema::StreamEvent> events) {
  return complete(CompleteOptions{schema::FinishReason::tool_calls, std::nullopt, std::nullopt, std::nullopt,
                                  std::nullopt},
                  std::move(events));
}

Response text(const std::string &value, const std::string &id) {
  return stop(textEvents(value, id));
}

Response textWithUsage(const std::string &value, const std::string &id, double inputTokens) {
  schema::Usage usage;
  usage.inputTokens = inputTokens;
  usage.nonCachedInputTokens = inputTokens;
  CompleteOptions options;
  options.reason = schema::FinishReason::stop;
  options.usage = usage;
  return complete(options, textEvents(value, id));
}

Response toolCall(const std::string &id, const std::string &name, const schema::Json &input) {
  schema::ToolCall call;
  call.id = id;
  call.name = name;
  call.input = input;
  return toolCalls({schema::stream_event::toolCall(std::move(call))});
}

Response failAfter(schema::AIError error, std::vector<schema::StreamEvent> events) {
  return Response{std::move(events), std::move(error), false};
}

Response hangAfter(std::vector<schema::StreamEvent> events) {
  return Response{std::move(events), std::nullopt, true};
}

TestLLM::TestLLM(Options options) : impl_(std::make_shared<Impl>(std::move(options))) {}

TestLLM::TestLLM(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}

void TestLLM::pushOne(Response response) { impl_->responses.push_back(std::move(response)); }

std::vector<Request> TestLLM::requests() const { return impl_->requests; }

void TestLLM::always(Response response) { impl_->constant = std::move(response); }

void TestLLM::serve(std::function<Response(const Request &)> responder) {
  impl_->responder = std::move(responder);
}

asio::awaitable<void> TestLLM::wait(size_t count) {
  auto impl = impl_;
  while (true) {
    if (impl->requests.size() >= count) co_return;
    auto executor = co_await asio::this_coro::executor;
    auto waiter = std::make_shared<ArrivalWaiter>(executor, count);
    impl->arrivalWaiters.push_back(waiter);
    std::error_code ignored;
    co_await waiter->timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
  }
}

Gate TestLLM::gate() {
  auto state = std::make_shared<Gate::State>();
  auto impl = impl_;
  state->onRelease = [impl, state] {
    if (impl->activeGate == state) impl->activeGate.reset();
  };
  impl->activeGate = state;
  return Gate{state};
}

EventStream TestLLM::stream(const Request &request, const StreamOptions &options) const {
  (void)options;
  struct StreamState {
    std::shared_ptr<Impl> impl;
    Request request;
    bool started = false;
    bool done = false;
    std::shared_ptr<Gate::State> gate;
    Response response;
    size_t index = 0;
    bool failed = false;
  };
  auto state = std::make_shared<StreamState>();
  state->impl = impl_;
  state->request = request;
  return EventStream([state]() mutable -> asio::awaitable<EventStream::Item> {
    using Item = EventStream::Item;
    if (state->done) co_return Item::ok(std::nullopt);
    if (!state->started) {
      state->started = true;
      auto &impl = *state->impl;
      Request observed = impl.options.transformRequest ? impl.options.transformRequest(state->request)
                                                       : state->request;
      const size_t count = impl.requests.size() + 1;
      impl.requests.push_back(observed);
      Response selected;
      try {
        if (!impl.responses.empty()) {
          selected = std::move(impl.responses.front());
          impl.responses.pop_front();
        } else if (impl.responder) {
          selected = impl.responder(state->request);
        } else if (impl.constant) {
          selected = *impl.constant;
        } else {
          throw std::runtime_error("TestLLM has no response for request " + std::to_string(count));
        }
      } catch (...) {
        for (auto &weak : impl.arrivalWaiters) {
          if (auto waiter = weak.lock(); waiter && impl.requests.size() >= waiter->target) waiter->timer.cancel();
        }
        state->done = true;
        throw;
      }
      // Assign the reply before waking arrival waiters.
      state->response = std::move(selected);
      state->gate = impl.activeGate;
      for (auto &weak : impl.arrivalWaiters) {
        if (auto waiter = weak.lock(); waiter && impl.requests.size() >= waiter->target) waiter->timer.cancel();
      }
      if (state->gate) co_await enterGate(state->gate);
    }
    if (state->index < state->response.events.size()) {
      co_return Item::ok(state->response.events[state->index++]);
    }
    if (state->response.error && !state->failed) {
      state->failed = true;
      co_return Item::err(*state->response.error);
    }
    if (state->response.hang) {
      auto executor = co_await asio::this_coro::executor;
      asio::steady_timer timer(executor);
      timer.expires_at(asio::steady_timer::time_point::max());
      std::error_code ignored;
      co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
      co_return Item::ok(std::nullopt);
    }
    state->done = true;
    co_return Item::ok(std::nullopt);
  });
}

route::client::TextOperations TestLLM::operations() const {
  route::client::TextOperations ops;
  auto self = impl_;
  ops.stream = [self](const Request &request, const StreamOptions &options) {
    TestLLM view(self);
    return view.stream(request, options);
  };
  ops.generate = [stream = ops.stream](const Request &request, const StreamOptions &options) {
    return route::client::generateWith(stream, request, options);
  };
  return ops;
}

asio::awaitable<lazycode::Result<schema::TextResponse, schema::AIError>> TestLLM::generate(
    const Request &request, const StreamOptions &options) const {
  auto ops = operations();
  co_return co_await ops.generate(request, options);
}

}  // namespace lazycode::ai::testing
