#pragma once

#include <asio.hpp>

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "util/result.hpp"

namespace lazycode::platform {

// How a command's environment and working directory are chosen.
struct CommandOptions {
  std::optional<std::string> cwd;
  // Explicit environment entries; nullopt removes an inherited variable.
  std::optional<std::map<std::string, std::optional<std::string>>> env;
  bool extendEnv = true;
  // Runs the child in its own session so its whole process group can be
  // signalled. Defaults to true, like Node on non-Windows platforms.
  bool detached = true;
};

struct Command {
  std::string command;
  std::vector<std::string> args;
  CommandOptions options;
};

struct ExitStatus {
  // Exactly one of the two is set: the exit code when the process exited
  // normally, the signal that terminated it otherwise.
  std::optional<int> code;
  std::optional<int> signal;

  bool operator==(const ExitStatus &) const = default;
};

// A spawned child process with piped stdin/stdout/stderr.
//
// The handle is safe to use from several coroutines at once: reads are
// independent, and wait() may be called by any number of waiters (including
// after it already returned). All operations run on the executor that spawned
// the process; the class is not thread-safe beyond that.
class ChildProcess {
 public:
  virtual ~ChildProcess() = default;

  virtual int pid() const = 0;
  virtual bool running() const = 0;

  // Writes all bytes to stdin. Errors (other than after the child closed the
  // pipe) are reported to the caller; stdin stays open until closeStdin.
  virtual asio::awaitable<Result<void, std::string>> writeStdin(std::string_view bytes) = 0;
  virtual void closeStdin() = 0;

  // Reads the next chunk of output. An empty string means end of file; the
  // reader also reports end of file once the post-exit capture deadline
  // closes a pipe that a descendant kept open.
  virtual asio::awaitable<Result<std::string, std::string>> readStdout() = 0;
  virtual asio::awaitable<Result<std::string, std::string>> readStderr() = 0;

  // Reaps the child and reports its status. Later calls repeat the result.
  virtual asio::awaitable<ExitStatus> wait() = 0;

  // Sends `signal` to the process group, falling back to the child alone.
  virtual void kill(int signal) = 0;

  // SIGTERM, escalating to SIGKILL after `forceKillAfter` when the child is
  // still alive. Returns once the child has been reaped.
  virtual asio::awaitable<void> terminate(std::chrono::milliseconds forceKillAfter) = 0;

  // Removes the child from the set of process groups killed when this
  // process exits. The child keeps running; its exit is still reaped.
  virtual void unref() = 0;
};

class Spawner {
 public:
  virtual ~Spawner() = default;

  // Fails with the operating system's error message when the command cannot
  // be launched (missing executable, inaccessible working directory, ...).
  virtual asio::awaitable<Result<std::shared_ptr<ChildProcess>, std::string>> spawn(
      const Command &command) = 0;
};

// How long output pipes may stay open after the child exited before they are
// closed; covers descendants that inherited stdout/stderr.
inline constexpr std::chrono::milliseconds captureDeadline{1000};

// Closing a child's scope escalates to SIGKILL after this by default.
inline constexpr std::chrono::milliseconds releaseForceKillAfter{3000};

// Linux implementation: fork/exec over pipes, pidfd for exit notification,
// and process-group signalling.
class LinuxSpawner final : public Spawner {
 public:
  explicit LinuxSpawner(asio::any_io_executor executor);

  asio::awaitable<Result<std::shared_ptr<ChildProcess>, std::string>> spawn(const Command &command) override;

 private:
  asio::any_io_executor executor_;
};

}  // namespace lazycode::platform
