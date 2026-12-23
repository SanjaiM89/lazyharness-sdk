#pragma once

#include <asio.hpp>

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

#include "platform/spawner.hpp"
#include "util/result.hpp"

namespace lazycode::util::process {

// The failure channel of run/runStream: a command description, the exit code
// when the command ran, captured stderr, and an underlying cause.
class AppProcessError : public std::runtime_error {
 public:
  explicit AppProcessError(std::string command, std::optional<int> exitCode = std::nullopt,
                           std::optional<std::string> stderrText = std::nullopt, std::string cause = {});

  [[nodiscard]] const std::string &command() const { return command_; }
  [[nodiscard]] std::optional<int> exitCode() const { return exitCode_; }
  [[nodiscard]] const std::optional<std::string> &stderrText() const { return stderr_; }

 private:
  std::string command_;
  std::optional<int> exitCode_;
  std::optional<std::string> stderr_;
};

struct RunOptions {
  bool combineOutput = false;
  std::optional<size_t> maxOutputBytes;
  std::optional<size_t> maxErrorBytes;
  std::optional<std::chrono::milliseconds> timeout;
  // Stdin sources, in precedence order: literal text/bytes, then a pull-based
  // stream of chunks (nullopt ends the stream).
  std::optional<std::string> stdinText;
  std::function<std::optional<std::string>()> stdinStream;
  std::stop_token signal;
};

struct RunStreamOptions {
  std::stop_token signal;
  bool includeStderr = false;
  std::optional<std::vector<int>> okExitCodes;
  std::optional<size_t> maxErrorBytes;
};

struct RunResult {
  std::string command;
  int exitCode = 0;
  // Only set when combineOutput merged stdout and stderr.
  std::optional<std::string> output;
  std::string stdoutText;
  std::string stderrText;
  std::optional<bool> outputTruncated;
  bool stdoutTruncated = false;
  bool stderrTruncated = false;
};

// Receives one line at a time; a line is delivered before the next chunk is
// read, so a slow handler applies backpressure to the child.
using LineHandler = std::function<void(const std::string &line)>;

class AppProcess {
 public:
  explicit AppProcess(platform::Spawner &spawner) : spawner_(spawner) {}

  // Runs a command to completion and collects its output. Arguments are
  // copied into the coroutine frame: awaitables are lazy, so references to
  // temporaries would dangle before the body starts.
  asio::awaitable<Result<RunResult, AppProcessError>> run(platform::Command command,
                                                          RunOptions options = {});

  // Runs a command and hands each non-empty output line to `onLine`.
  asio::awaitable<Result<void, AppProcessError>> runStream(platform::Command command,
                                                           RunStreamOptions options, LineHandler onLine);

 private:
  platform::Spawner &spawner_;
};

// Returns `result` when the exit code is 0, else an AppProcessError carrying
// the exit code and stderr.
Result<RunResult, AppProcessError> requireSuccess(RunResult result);

// Like requireSuccess, but allows any of `codes`.
Result<RunResult, AppProcessError> requireExitIn(std::vector<int> codes, RunResult result);

// The one-line description used in errors and results: command plus args.
std::string describeCommand(const platform::Command &command);

}  // namespace lazycode::util::process
