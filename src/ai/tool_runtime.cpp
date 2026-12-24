#include "ai/tool_runtime.hpp"

#include <exception>
#include <mutex>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace lazycode::ai::tool_runtime {
namespace {

using Json = lazycode::schema::Json;
using Outcome = lazycode::Result<DispatchResult, schema::AIError>;

DispatchResult resultFor(const schema::ToolCallPart &call, schema::ToolResultValue value) {
  schema::ToolResult event;
  event.id = call.id;
  event.name = call.name;
  event.nameSpace = call.nameSpace;
  event.result = value;
  event.native = call.native;
  DispatchResult out;
  out.result = std::move(value);
  out.events.push_back(schema::stream_event::toolResult(std::move(event)));
  return out;
}

schema::ToolResultValue errorResult(const std::string &message) {
  return schema::ToolResultError{Json(message)};
}

std::string qualifiedName(const schema::ToolCallPart &call) {
  if (!call.nameSpace) return call.name;
  return *call.nameSpace + "." + call.name;
}

const tool::Tool *findTool(const std::vector<tool::Tool> &tools, const std::string &name) {
  for (const auto &item : tools) {
    if (item.name == name) return &item;
  }
  return nullptr;
}

schema::AIError invalidOutput(const std::string &message) {
  schema::InvalidOutput reason;
  reason.message = message;
  return schema::AIError{reason, std::nullopt};
}

std::string thrownMessage(const std::exception &error) {
  const char *message = error.what();
  return message == nullptr ? "Unknown error" : std::string(message);
}

}  // namespace

asio::awaitable<lazycode::Result<DispatchResult, schema::AIError>> dispatch(
    const std::vector<tool::Tool> &tools, const schema::ToolCallPart &call) {
  using DispatchOutcome = lazycode::Result<DispatchResult, schema::AIError>;
  const std::string name = qualifiedName(call);
  const tool::Tool *found = findTool(tools, name);
  if (found == nullptr) {
    co_return DispatchOutcome::ok(resultFor(
        call, errorResult("No tool named \"" + name +
                          "\" is currently available. Please use a tool from the available tool list.")));
  }
  if (!found->execute) {
    co_return DispatchOutcome::ok(
        resultFor(call, errorResult("Tool has no execute handler: " + name)));
  }

  const tool::CompiledTool &codecs = tool::compiled(*found);
  auto decoded = codecs.decode(call.input);
  if (!decoded) {
    co_return DispatchOutcome::ok(
        resultFor(call, errorResult("Invalid tool input: " + decoded.error().message())));
  }
  const Json decodedInput = std::move(decoded).value();

  tool::ExecuteContext context;
  context.id = call.id;
  context.name = call.name;
  context.nameSpace = call.nameSpace;

  lazycode::Result<Json, schema::ToolFailure> executed =
      lazycode::Result<Json, schema::ToolFailure>::err(schema::ToolFailure{"Tool execution failed"});
  try {
    executed = co_await found->execute(decodedInput, context);
  } catch (const std::exception &error) {
    schema::ToolFailure failure;
    failure.message = thrownMessage(error);
    executed = lazycode::Result<Json, schema::ToolFailure>::err(std::move(failure));
  } catch (...) {
    schema::ToolFailure failure;
    failure.message = "Unknown error";
    executed = lazycode::Result<Json, schema::ToolFailure>::err(std::move(failure));
  }

  if (!executed) {
    co_return DispatchOutcome::ok(resultFor(call, errorResult(executed.error().message)));
  }

  auto encoded = codecs.encode(executed.value());
  if (!encoded) {
    co_return DispatchOutcome::err(invalidOutput("Tool " + found->name +
                                                 " returned a value that doesn't match its output schema: " +
                                                 encoded.error().message()));
  }
  const Json encodedOutput = std::move(encoded).value();

  schema::ToolResultValue projected;
  if (codecs.legacyResult && schema::isToolResultValue(encodedOutput)) {
    projected = schema::makeToolResultValue(encodedOutput);
  } else {
    projected = tool::project(*found, decodedInput, call.id, encodedOutput);
  }
  co_return DispatchOutcome::ok(resultFor(call, std::move(projected)));
}

asio::awaitable<lazycode::Result<std::vector<DispatchResult>, schema::AIError>> runTools(
    const std::vector<tool::Tool> &tools, const std::vector<PendingCall> &calls) {
  using BatchOutcome = lazycode::Result<std::vector<DispatchResult>, schema::AIError>;
  if (calls.empty()) co_return BatchOutcome::ok({});

  const auto executor = co_await asio::this_coro::executor;
  struct BatchState {
    explicit BatchState(const asio::any_io_executor &executor, std::size_t count)
        : slots(count), remaining(count), timer(executor) {
      timer.expires_at(asio::steady_timer::time_point::max());
    }

    std::mutex mutex;
    std::vector<std::optional<Outcome>> slots;
    std::size_t remaining = 0;
    asio::steady_timer timer;
  };
  auto state = std::make_shared<BatchState>(executor, calls.size());
  for (std::size_t index = 0; index < calls.size(); ++index) {
    const PendingCall item = calls[index];
    asio::co_spawn(
        executor,
        [&tools, item, state, index, executor]() -> asio::awaitable<void> {
          Outcome outcome = [&]() -> Outcome {
            if (item.error) return Outcome::ok(resultFor(item.call, errorResult(*item.error)));
            return Outcome::err(invalidOutput("Tool dispatch failed"));
          }();
          if (!item.error) {
            try {
              outcome = co_await dispatch(tools, item.call);
            } catch (const std::exception &error) {
              outcome = Outcome::err(invalidOutput("Tool dispatch failed: " + thrownMessage(error)));
            } catch (...) {
              outcome = Outcome::err(invalidOutput("Tool dispatch failed"));
            }
          }
          bool last = false;
          {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->slots[index] = std::move(outcome);
            last = --state->remaining == 0;
          }
          if (last) {
            asio::post(executor, [state] { state->timer.cancel(); });
          }
        },
        asio::detached);
  }

  std::error_code ignored;
  co_await state->timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));

  std::vector<DispatchResult> out;
  out.reserve(calls.size());
  for (auto &slot : state->slots) {
    if (!slot) co_return BatchOutcome::err(invalidOutput("Tool dispatch did not complete"));
    if (!*slot) co_return BatchOutcome::err(slot->error());
    out.push_back(std::move(slot->value()));
  }
  co_return BatchOutcome::ok(std::move(out));
}

}  // namespace lazycode::ai::tool_runtime
