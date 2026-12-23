#include "util/process.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <asio/experimental/cancellation_condition.hpp>
#include <asio/experimental/parallel_group.hpp>

namespace lazycode::util::process {
namespace {

using platform::ChildProcess;
using platform::Command;
using platform::ExitStatus;

std::string trim(std::string_view text) {
  const size_t begin = text.find_first_not_of(" \t\r\n");
  if (begin == std::string_view::npos) return {};
  const size_t end = text.find_last_not_of(" \t\r\n");
  return std::string(text.substr(begin, end - begin + 1));
}

std::string buildMessage(const std::string &command, std::optional<int> exitCode,
                         const std::optional<std::string> &stderrText, const std::string &cause) {
  std::string detail = stderrText ? trim(*stderrText) : std::string();
  if (detail.empty()) detail = cause;
  const std::string status = exitCode ? " (exit " + std::to_string(*exitCode) + ")" : "";
  return "Command failed" + status + ": " + command + (detail.empty() ? "" : ": " + detail);
}

// Wakes one waiter whenever a producer updates shared state. Single-threaded
// per executor, like the coroutines that use it.
class Event {
 public:
  explicit Event(asio::any_io_executor executor) : timer_(std::move(executor)) {}

  void notify() {
    ++generation_;
    timer_.cancel();
  }

  asio::awaitable<void> wait() {
    if (generation_ != seen_) {
      seen_ = generation_;
      co_return;
    }
    timer_.expires_at(std::chrono::steady_clock::time_point::max());
    std::error_code ignored;
    co_await timer_.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
    seen_ = generation_;
  }

 private:
  asio::steady_timer timer_;
  uint64_t generation_ = 0;
  uint64_t seen_ = 0;
};

struct Collector {
  std::string data;
  size_t seen = 0;
  bool truncated = false;
  std::string error;
};

// Mirrors the upstream fold: keep at most `max` bytes but count every byte so
// truncation is reported once the input exceeds the cap.
void appendChunk(Collector &collector, std::string_view chunk, std::optional<size_t> max) {
  if (!max) {
    collector.data.append(chunk);
    return;
  }
  const size_t remaining = *max > collector.seen ? *max - collector.seen : 0;
  if (remaining > 0) collector.data.append(chunk.substr(0, std::min(remaining, chunk.size())));
  collector.seen += chunk.size();
  if (collector.seen > *max) collector.truncated = true;
}

enum class Wake { exited, timeout, aborted };

asio::awaitable<Wake> waitExit(std::shared_ptr<ChildProcess> child) {
  co_await child->wait();
  co_return Wake::exited;
}

asio::awaitable<Wake> waitTimeout(std::optional<std::chrono::milliseconds> timeout) {
  asio::steady_timer timer(co_await asio::this_coro::executor);
  if (timeout) {
    timer.expires_after(*timeout);
  } else {
    timer.expires_at(std::chrono::steady_clock::time_point::max());
  }
  std::error_code ignored;
  co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
  co_return Wake::timeout;
}

asio::awaitable<Wake> waitAbort(std::stop_token signal) {
  const asio::any_io_executor executor = co_await asio::this_coro::executor;
  if (signal.stop_requested()) co_return Wake::aborted;
  // Shared so a posted cancellation can never touch a destroyed coroutine.
  struct State {
    explicit State(asio::any_io_executor executor) : timer(std::move(executor)) {}
    asio::steady_timer timer;
  };
  auto state = std::make_shared<State>(executor);
  state->timer.expires_at(std::chrono::steady_clock::time_point::max());
  std::stop_callback callback(signal, [state, executor] {
    asio::post(executor, [state] { state->timer.cancel(); });
  });
  std::error_code ignored;
  co_await state->timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
  co_return Wake::aborted;
}

// Completes when the child exits, the timeout elapses, or the signal is
// requested; the losers are cancelled.
asio::awaitable<Wake> raceFirst(std::shared_ptr<ChildProcess> child,
                                std::optional<std::chrono::milliseconds> timeout, std::stop_token signal) {
  const asio::any_io_executor executor = co_await asio::this_coro::executor;
  auto group = asio::experimental::make_parallel_group(
      asio::co_spawn(executor, waitExit(child), asio::deferred),
      asio::co_spawn(executor, waitTimeout(timeout), asio::deferred),
      asio::co_spawn(executor, waitAbort(signal), asio::deferred));
  const auto results = co_await group.async_wait(asio::experimental::wait_for_one(), asio::deferred);
  switch (std::get<0>(results)[0]) {
    case 0:
      co_return Wake::exited;
    case 1:
      co_return Wake::timeout;
    default:
      co_return Wake::aborted;
  }
}

struct RunState {
  explicit RunState(asio::any_io_executor executor) : event(std::move(executor)) {}
  Collector out;
  Collector err;
  Collector combined;
  bool outDone = false;
  bool errDone = false;
  bool stdinDone = true;
  Event event;
};

asio::awaitable<void> pumpOutput(std::shared_ptr<ChildProcess> child, std::shared_ptr<RunState> state,
                                 bool fromStdout, bool combine, std::optional<size_t> maxOutput,
                                 std::optional<size_t> maxError) {
  while (true) {
    std::optional<Result<std::string, std::string>> chunk;
    if (fromStdout) {
      chunk = co_await child->readStdout();
    } else {
      chunk = co_await child->readStderr();
    }
    if (!chunk->hasValue()) {
      (fromStdout ? state->out : state->err).error = chunk->error();
      break;
    }
    if (chunk->value().empty()) break;
    if (combine) {
      appendChunk(state->combined, chunk->value(), maxOutput);
    } else if (fromStdout) {
      appendChunk(state->out, chunk->value(), maxOutput);
    } else {
      appendChunk(state->err, chunk->value(), maxError);
    }
    state->event.notify();
  }
  if (fromStdout) {
    state->outDone = true;
  } else {
    state->errDone = true;
  }
  state->event.notify();
}

asio::awaitable<void> pumpStdin(std::shared_ptr<ChildProcess> child, std::shared_ptr<RunState> state,
                                RunOptions options) {
  if (options.stdinText) {
    co_await child->writeStdin(*options.stdinText);
  } else if (options.stdinStream) {
    while (const auto chunk = options.stdinStream()) co_await child->writeStdin(*chunk);
  }
  child->closeStdin();
  state->stdinDone = true;
  state->event.notify();
}

struct StreamState {
  explicit StreamState(asio::any_io_executor executor) : event(std::move(executor)) {}

  LineHandler onLine;
  bool includeStderr = false;
  std::string pending;
  Collector diagnostics;
  bool outDone = false;
  bool errDone = false;
  std::string error;
  Event event;

  void feed(std::string_view bytes) {
    pending.append(bytes);
    size_t newline = 0;
    while ((newline = pending.find('\n')) != std::string::npos) {
      std::string line = pending.substr(0, newline);
      pending.erase(0, newline + 1);
      emit(std::move(line));
    }
  }

  void emit(std::string line) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!line.empty() && onLine) onLine(line);
  }

  void finish() {
    if (pending.empty()) return;
    emit(std::exchange(pending, std::string{}));
  }
};

asio::awaitable<void> pumpStream(std::shared_ptr<ChildProcess> child, std::shared_ptr<StreamState> state,
                                 bool fromStdout, std::optional<size_t> maxError) {
  while (true) {
    std::optional<Result<std::string, std::string>> chunk;
    if (fromStdout) {
      chunk = co_await child->readStdout();
    } else {
      chunk = co_await child->readStderr();
    }
    if (!chunk->hasValue()) {
      state->error = chunk->error();
      break;
    }
    if (chunk->value().empty()) break;
    if (fromStdout) {
      state->feed(chunk->value());
    } else {
      appendChunk(state->diagnostics, chunk->value(), maxError);
      if (state->includeStderr) state->feed(chunk->value());
    }
    state->event.notify();
  }
  if (fromStdout) {
    state->outDone = true;
  } else {
    state->errDone = true;
  }
  state->event.notify();
}

}  // namespace

AppProcessError::AppProcessError(std::string command, std::optional<int> exitCode,
                                 std::optional<std::string> stderrText, std::string cause)
    : std::runtime_error(buildMessage(command, exitCode, stderrText, cause)),
      command_(std::move(command)),
      exitCode_(exitCode),
      stderr_(std::move(stderrText)) {}

std::string describeCommand(const Command &command) {
  std::string description = command.command;
  for (const std::string &arg : command.args) description += " " + arg;
  return description;
}

Result<RunResult, AppProcessError> requireSuccess(RunResult result) {
  if (result.exitCode == 0) return Result<RunResult, AppProcessError>::ok(std::move(result));
  return Result<RunResult, AppProcessError>::err(
      AppProcessError(result.command, result.exitCode, result.stderrText));
}

Result<RunResult, AppProcessError> requireExitIn(std::vector<int> codes, RunResult result) {
  if (std::find(codes.begin(), codes.end(), result.exitCode) != codes.end()) {
    return Result<RunResult, AppProcessError>::ok(std::move(result));
  }
  return Result<RunResult, AppProcessError>::err(
      AppProcessError(result.command, result.exitCode, result.stderrText));
}

asio::awaitable<Result<RunResult, AppProcessError>> AppProcess::run(Command command,
                                                                    RunOptions options) {
  using Run = Result<RunResult, AppProcessError>;
  const std::string description = describeCommand(command);
  auto spawned = co_await spawner_.spawn(command);
  if (!spawned) {
    co_return Run::err(AppProcessError(description, std::nullopt, std::nullopt, spawned.error()));
  }
  auto child = std::move(spawned.value());
  const asio::any_io_executor executor = co_await asio::this_coro::executor;

  auto state = std::make_shared<RunState>(executor);
  const bool hasStdin = options.stdinText.has_value() || options.stdinStream;
  state->stdinDone = !hasStdin;
  if (hasStdin) asio::co_spawn(executor, pumpStdin(child, state, options), asio::detached);
  asio::co_spawn(executor,
                 pumpOutput(child, state, true, options.combineOutput, options.maxOutputBytes,
                            options.maxErrorBytes),
                 asio::detached);
  asio::co_spawn(executor,
                 pumpOutput(child, state, false, options.combineOutput, options.maxOutputBytes,
                            options.maxErrorBytes),
                 asio::detached);

  const Wake wake = co_await raceFirst(child, options.timeout, options.signal);
  if (wake != Wake::exited) co_await child->terminate(platform::releaseForceKillAfter);
  // A child that exited without reading its input leaves the writer blocked
  // on a full pipe; closing the descriptor interrupts it.
  if (!state->stdinDone) child->closeStdin();

  while (!(state->outDone && state->errDone && state->stdinDone)) co_await state->event.wait();

  if (wake == Wake::aborted) {
    co_return Run::err(AppProcessError(description, std::nullopt, std::nullopt, "Aborted"));
  }
  if (wake == Wake::timeout) {
    co_return Run::err(AppProcessError(description, std::nullopt, std::nullopt, "Timed out"));
  }

  const ExitStatus status = co_await child->wait();
  if (!status.code) {
    const std::string signal = status.signal ? std::to_string(*status.signal) : "unknown";
    co_return Run::err(AppProcessError(description, std::nullopt, std::nullopt,
                                       "Process interrupted due to receipt of signal: '" + signal + "'"));
  }
  if (!state->out.error.empty()) {
    co_return Run::err(AppProcessError(description, std::nullopt, std::nullopt, state->out.error));
  }
  if (!state->err.error.empty()) {
    co_return Run::err(AppProcessError(description, std::nullopt, std::nullopt, state->err.error));
  }

  RunResult result;
  result.command = description;
  result.exitCode = *status.code;
  if (options.combineOutput) {
    result.output = std::move(state->combined.data);
    result.outputTruncated = state->combined.truncated;
  } else {
    result.stdoutText = std::move(state->out.data);
    result.stderrText = std::move(state->err.data);
    result.stdoutTruncated = state->out.truncated;
    result.stderrTruncated = state->err.truncated;
  }
  co_return Run::ok(std::move(result));
}

asio::awaitable<Result<void, AppProcessError>> AppProcess::runStream(Command command,
                                                                     RunStreamOptions options,
                                                                     LineHandler onLine) {
  using Run = Result<void, AppProcessError>;
  const std::string description = describeCommand(command);
  auto spawned = co_await spawner_.spawn(command);
  if (!spawned) {
    co_return Run::err(AppProcessError(description, std::nullopt, std::nullopt, spawned.error()));
  }
  auto child = std::move(spawned.value());
  const asio::any_io_executor executor = co_await asio::this_coro::executor;

  auto state = std::make_shared<StreamState>(executor);
  state->onLine = onLine;
  state->includeStderr = options.includeStderr;
  asio::co_spawn(executor, pumpStream(child, state, true, options.maxErrorBytes), asio::detached);
  asio::co_spawn(executor, pumpStream(child, state, false, options.maxErrorBytes), asio::detached);

  const Wake wake = co_await raceFirst(child, std::nullopt, options.signal);
  if (wake != Wake::exited) co_await child->terminate(platform::releaseForceKillAfter);
  while (!(state->outDone && state->errDone)) co_await state->event.wait();
  state->finish();

  if (wake == Wake::aborted) {
    co_return Run::err(AppProcessError(description, std::nullopt, std::nullopt, "Aborted"));
  }
  if (!state->error.empty()) {
    co_return Run::err(AppProcessError(description, std::nullopt, std::nullopt, state->error));
  }

  const ExitStatus status = co_await child->wait();
  if (!status.code) {
    const std::string signal = status.signal ? std::to_string(*status.signal) : "unknown";
    co_return Run::err(AppProcessError(description, std::nullopt, std::nullopt,
                                       "Process interrupted due to receipt of signal: '" + signal + "'"));
  }
  const std::vector<int> &allowed = options.okExitCodes.value_or(std::vector<int>{});
  if (!allowed.empty() && std::find(allowed.begin(), allowed.end(), *status.code) == allowed.end()) {
    co_return Run::err(AppProcessError(description, *status.code, state->diagnostics.data));
  }
  co_return Run::ok();
}

}  // namespace lazycode::util::process
