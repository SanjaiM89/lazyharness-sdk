#include "platform/spawner.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <mutex>
#include <set>
#include <utility>

#include <asio/experimental/parallel_group.hpp>
#include <asio/posix/stream_descriptor.hpp>

extern char **environ;

namespace lazycode::platform {
namespace {

// Process groups of running children, killed synchronously when this process
// exits so a shutdown deadline or crash cannot orphan them. The set is
// intentionally leaked so the exit handler can never outlive it.
std::set<pid_t> &runningGroups() {
  static auto *groups = new std::set<pid_t>();
  return *groups;
}

void killGroups() {
  for (const pid_t pid : runningGroups()) {
    ::kill(-pid, SIGKILL);
  }
}

void trackGroup(pid_t pid) {
  static bool hooked = false;
  if (!hooked) {
    std::atexit(killGroups);
    hooked = true;
  }
  runningGroups().insert(pid);
}

void untrackGroup(pid_t pid) { runningGroups().erase(pid); }

void setNonBlocking(int fd) {
  const int flags = ::fcntl(fd, F_GETFL);
  if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

std::vector<std::string> buildEnvironment(const CommandOptions &options) {
  std::vector<std::string> entries;
  if (!options.env || options.extendEnv) {
    for (char **entry = environ; *entry != nullptr; ++entry) entries.emplace_back(*entry);
  }
  if (!options.env) return entries;
  for (const auto &[key, value] : *options.env) {
    std::erase_if(entries, [&key](const std::string &entry) {
      return entry.size() > key.size() && entry.compare(0, key.size(), key) == 0 && entry[key.size()] == '=';
    });
    if (value) entries.push_back(key + "=" + *value);
  }
  return entries;
}

}  // namespace

class LinuxChild final : public ChildProcess, public std::enable_shared_from_this<LinuxChild> {
 public:
  LinuxChild(asio::any_io_executor executor, pid_t pid, int input, int output, int errors)
      : executor_(std::move(executor)),
        pid_(pid),
        stdin_(executor_, input),
        stdout_(executor_, output),
        stderr_(executor_, errors),
        exitEvent_(executor_),
        captureTimer_(executor_) {}

  ~LinuxChild() override {
    // The reaper keeps the child alive until it exits; this only fires when the
    // executor is torn down first.
    if (!exited_) kill(SIGKILL);
  }

  int pid() const override { return pid_; }
  bool running() const override { return !exited_; }

  void start() { asio::co_spawn(executor_, reap(), asio::detached); }

  asio::awaitable<Result<void, std::string>> writeStdin(std::string_view bytes) override {
    if (!stdinOpen_) co_return Result<void, std::string>::err("stdin is closed");
    std::error_code error;
    co_await asio::async_write(stdin_, asio::buffer(bytes), asio::redirect_error(asio::use_awaitable, error));
    if (error) co_return Result<void, std::string>::err(error.message());
    co_return Result<void, std::string>::ok();
  }

  void closeStdin() override {
    if (!stdinOpen_) return;
    stdinOpen_ = false;
    std::error_code ignored;
    stdin_.close(ignored);
  }

  asio::awaitable<Result<std::string, std::string>> readStdout() override {
    co_return co_await read(stdout_, stdoutOpen_);
  }

  asio::awaitable<Result<std::string, std::string>> readStderr() override {
    co_return co_await read(stderr_, stderrOpen_);
  }

  asio::awaitable<ExitStatus> wait() override {
    if (exited_) co_return status_;
    exitEvent_.expires_at(std::chrono::steady_clock::time_point::max());
    std::error_code ignored;
    co_await exitEvent_.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
    co_return status_;
  }

  void kill(int signal) override {
    if (exited_) return;
    if (::kill(-pid_, signal) != 0) ::kill(pid_, signal);
  }

  asio::awaitable<void> terminate(std::chrono::milliseconds forceKillAfter) override {
    if (exited_) co_return;
    kill(SIGTERM);
    asio::steady_timer timer(executor_, forceKillAfter);
    std::error_code timerError;
    auto group = asio::experimental::make_parallel_group(
        asio::co_spawn(executor_, wait(), asio::deferred),
        asio::co_spawn(executor_, timer.async_wait(asio::redirect_error(asio::use_awaitable, timerError)),
                       asio::deferred));
    const auto results = co_await group.async_wait(asio::experimental::wait_for_one(), asio::deferred);
    if (std::get<0>(results)[0] == 0) co_return;
    kill(SIGKILL);
    co_await wait();
    co_return;
  }

  void unref() override { untrackGroup(pid_); }

 private:
  asio::awaitable<Result<std::string, std::string>> read(asio::posix::stream_descriptor &descriptor,
                                                              bool &open) {
    if (!open) co_return Result<std::string, std::string>::ok("");
    char buffer[65536];
    std::error_code error;
    const size_t count = co_await descriptor.async_read_some(asio::buffer(buffer),
                                                             asio::redirect_error(asio::use_awaitable, error));
    if (error == asio::error::eof || error == asio::error::operation_aborted ||
        error == asio::error::bad_descriptor) {
      open = false;
      if (!stdoutOpen_ && !stderrOpen_) captureTimer_.cancel();
      co_return Result<std::string, std::string>::ok("");
    }
    if (error) co_return Result<std::string, std::string>::err(error.message());
    co_return Result<std::string, std::string>::ok(std::string(buffer, count));
  }

  // Reaps the child once it exits, then wakes every waiter. Started once per
  // child so cancelling a waiter never loses the exit status.
  asio::awaitable<void> reap() {
    [[maybe_unused]] const auto self = shared_from_this();
    bool reaped = false;
    int rawStatus = 0;
    const int pidfd = static_cast<int>(::syscall(SYS_pidfd_open, pid_, 0));
    if (pidfd >= 0) {
      asio::posix::stream_descriptor descriptor(executor_, pidfd);
      std::error_code ignored;
      co_await descriptor.async_wait(asio::posix::descriptor_base::wait_read,
                                     asio::redirect_error(asio::use_awaitable, ignored));
      reaped = ::waitpid(pid_, &rawStatus, 0) == pid_;
    } else {
      asio::steady_timer timer(executor_);
      while (true) {
        const pid_t waited = ::waitpid(pid_, &rawStatus, WNOHANG);
        if (waited == pid_) {
          reaped = true;
          break;
        }
        if (waited < 0) break;
        timer.expires_after(std::chrono::milliseconds(10));
        std::error_code ignored;
        co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
      }
    }
    if (reaped) {
      if (WIFEXITED(rawStatus)) {
        status_.code = WEXITSTATUS(rawStatus);
      } else if (WIFSIGNALED(rawStatus)) {
        status_.signal = WTERMSIG(rawStatus);
      }
    }
    exited_ = true;
    untrackGroup(pid_);
    exitEvent_.cancel();
    startCaptureDeadline();
    co_return;
  }

  // Once the child exited, a descendant may still hold its output pipes open.
  // Close them after the capture deadline so readers finish.
  void startCaptureDeadline() {
    const auto self = shared_from_this();
    captureTimer_.expires_after(captureDeadline);
    captureTimer_.async_wait([self](std::error_code error) {
      if (error) return;
      if (self->stdoutOpen_) self->closeOutput(self->stdout_, self->stdoutOpen_);
      if (self->stderrOpen_) self->closeOutput(self->stderr_, self->stderrOpen_);
    });
  }

  static void closeOutput(asio::posix::stream_descriptor &descriptor, bool &open) {
    open = false;
    descriptor.cancel();
    std::error_code ignored;
    descriptor.close(ignored);
  }

  asio::any_io_executor executor_;
  pid_t pid_;
  asio::posix::stream_descriptor stdin_;
  asio::posix::stream_descriptor stdout_;
  asio::posix::stream_descriptor stderr_;
  asio::steady_timer exitEvent_;
  asio::steady_timer captureTimer_;
  ExitStatus status_;
  bool stdinOpen_ = true;
  bool stdoutOpen_ = true;
  bool stderrOpen_ = true;
  bool exited_ = false;
};

LinuxSpawner::LinuxSpawner(asio::any_io_executor executor) : executor_(std::move(executor)) {
  // Like libuv, ignore SIGPIPE process-wide: writing to a child that already
  // exited must surface as an error on the pipe, not kill this process.
  static std::once_flag once;
  std::call_once(once, [] { ::signal(SIGPIPE, SIG_IGN); });
}

asio::awaitable<Result<std::shared_ptr<ChildProcess>, std::string>> LinuxSpawner::spawn(
    const Command &command) {
  using SpawnResult = Result<std::shared_ptr<ChildProcess>, std::string>;

  if (command.options.cwd) {
    std::error_code error;
    const bool accessible = ::access(command.options.cwd->c_str(), X_OK) == 0 ||
                            ::access(command.options.cwd->c_str(), F_OK) == 0;
    if (!accessible) co_return SpawnResult::err(std::strerror(errno));
  }

  int input[2];
  int output[2];
  int errors[2];
  int failure[2];
  if (::pipe2(input, O_CLOEXEC) != 0 || ::pipe2(output, O_CLOEXEC) != 0 || ::pipe2(errors, O_CLOEXEC) != 0 ||
      ::pipe2(failure, O_CLOEXEC) != 0) {
    const std::string message = std::strerror(errno);
    for (int *pair : {input, output, errors, failure}) {
      for (int fd : {pair[0], pair[1]}) {
        if (fd > 0) ::close(fd);
      }
    }
    co_return SpawnResult::err(message);
  }

  std::vector<char *> argv;
  argv.push_back(const_cast<char *>(command.command.c_str()));
  for (const std::string &arg : command.args) argv.push_back(const_cast<char *>(arg.c_str()));
  argv.push_back(nullptr);

  std::vector<std::string> environment = buildEnvironment(command.options);
  std::vector<char *> envp;
  envp.reserve(environment.size() + 1);
  for (std::string &entry : environment) envp.push_back(entry.data());
  envp.push_back(nullptr);

  const pid_t pid = ::fork();
  if (pid < 0) {
    const std::string message = std::strerror(errno);
    for (int *pair : {input, output, errors, failure}) {
      for (int fd : {pair[0], pair[1]}) {
        if (fd > 0) ::close(fd);
      }
    }
    co_return SpawnResult::err(message);
  }

  if (pid == 0) {
    if (command.options.detached) ::setsid();
    // The parent ignores SIGPIPE for its pipe writes; children expect the
    // platform default.
    ::signal(SIGPIPE, SIG_DFL);
    ::dup2(input[0], STDIN_FILENO);
    ::dup2(output[1], STDOUT_FILENO);
    ::dup2(errors[1], STDERR_FILENO);
    if (input[0] > STDERR_FILENO) ::close(input[0]);
    if (output[1] > STDERR_FILENO) ::close(output[1]);
    if (errors[1] > STDERR_FILENO) ::close(errors[1]);
    ::close(input[1]);
    ::close(output[0]);
    ::close(errors[0]);
    ::close(failure[0]);
    if (command.options.cwd && ::chdir(command.options.cwd->c_str()) != 0) {
      const int code = errno;
      [[maybe_unused]] const ssize_t written = ::write(failure[1], &code, sizeof code);
      ::_exit(127);
    }
    ::execvpe(command.command.c_str(), argv.data(), envp.data());
    const int code = errno;
    [[maybe_unused]] const ssize_t written = ::write(failure[1], &code, sizeof code);
    ::_exit(127);
  }

  ::close(input[0]);
  ::close(output[1]);
  ::close(errors[1]);
  ::close(failure[1]);

  int childError = 0;
  ssize_t read = 0;
  do {
    read = ::read(failure[0], &childError, sizeof childError);
  } while (read < 0 && errno == EINTR);
  ::close(failure[0]);

  if (read == static_cast<ssize_t>(sizeof childError)) {
    ::close(input[1]);
    ::close(output[0]);
    ::close(errors[0]);
    ::waitpid(pid, nullptr, 0);
    co_return SpawnResult::err(std::strerror(childError));
  }

  setNonBlocking(input[1]);
  setNonBlocking(output[0]);
  setNonBlocking(errors[0]);

  auto child = std::make_shared<LinuxChild>(executor_, pid, input[1], output[0], errors[0]);
  if (command.options.detached) trackGroup(pid);
  child->start();
  co_return SpawnResult::ok(std::move(child));
}

}  // namespace lazycode::platform
