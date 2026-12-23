#include "schema/tool_runtime.hpp"

#include <exception>
#include <stdexcept>
#include <utility>

namespace lazycode::schema::tool {

namespace {

asio::awaitable<void> settleCancel(const DurableOptions &options, const Json &data, const Context &context) {
  // Cancellation failures are ignored: the call already failed or was
  // interrupted, and cancel only stops started work.
  try {
    auto cancelled = co_await options.cancel(data, context);
    (void)cancelled;
  } catch (...) {
  }
}

Execute composeDurable(DurableOptions options) {
  return [options = std::move(options)](const Json &input, const Context &context) -> asio::awaitable<CallResult> {
    // Nothing between start returning and wait running can be interrupted, so
    // started work is always waited on or cancelled.
    auto started = co_await options.start(input, context);
    if (!started) co_return CallResult::err(started.error());
    const Json data = started.value();
    std::optional<CallResult> waited;
    std::exception_ptr failure;
    try {
      waited = co_await options.wait(data, context);
    } catch (...) {
      failure = std::current_exception();
    }
    if (failure || !*waited) co_await settleCancel(options, data, context);
    if (failure) std::rethrow_exception(failure);
    co_return *waited;
  };
}

}  // namespace

asio::awaitable<CallResult> ExecuteHandle::operator()(const Json &input, const Context &context) const {
  co_return co_await execute(input, context);
}

ExecuteHandle idempotent(ExecuteHandle execute) {
  if (execute.durable) throw std::runtime_error("A durable execute can't also be idempotent");
  execute.idempotent = true;
  return execute;
}

ExecuteHandle durable(DurableOptions options) {
  ExecuteHandle handle{composeDurable(options)};
  handle.durable = std::move(options);
  return handle;
}

bool isIdempotent(const ExecuteHandle &execute) { return execute.idempotent; }

std::optional<DurableOptions> durablePhases(const ExecuteHandle &execute) { return execute.durable; }

}  // namespace lazycode::schema::tool
