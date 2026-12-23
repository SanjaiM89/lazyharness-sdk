#include <catch2/catch_test_macros.hpp>

#include <array>
#include <csignal>
#include <memory>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "util/process_signal.hpp"

using namespace lazycode::util;

TEST_CASE("an installed signal survives absent and removed subscribers", "[process-signal]") {
  int outPipe[2];
  int errPipe[2];
  REQUIRE(::pipe(outPipe) == 0);
  REQUIRE(::pipe(errPipe) == 0);
  const pid_t child = ::fork();
  REQUIRE(child >= 0);
  if (child == 0) {
    ::dup2(outPipe[1], STDOUT_FILENO);
    ::dup2(errPipe[1], STDERR_FILENO);
    ::close(outPipe[0]);
    ::close(outPipe[1]);
    ::close(errPipe[0]);
    ::close(errPipe[1]);
    int ignored = 0;
    process_signal::install(
        SIGUSR2,
        [&ignored] {
          const char *line = "ignored\n";
          const ssize_t written = ::write(STDOUT_FILENO, line, 8);
          (void)written;
          if (++ignored == 2) ::_exit(0);
          auto remove = std::make_shared<std::function<void()>>();
          *remove = process_signal::subscribe(
              SIGUSR2,
              [remove] {
                const char *line = "captured\n";
                const ssize_t written = ::write(STDOUT_FILENO, line, 9);
                (void)written;
                (*remove)();
                ::raise(SIGUSR2);
              });
          ::raise(SIGUSR2);
        });
    ::raise(SIGUSR2);
    while (true) ::pause();
  }
  ::close(outPipe[1]);
  ::close(errPipe[1]);
  const auto readAll = [](int fd) {
    std::string out;
    char buffer[256];
    ssize_t received;
    while ((received = ::read(fd, buffer, sizeof(buffer))) > 0) out.append(buffer, static_cast<size_t>(received));
    return out;
  };
  const std::string outText = readAll(outPipe[0]);
  const std::string errText = readAll(errPipe[0]);
  ::close(outPipe[0]);
  ::close(errPipe[0]);
  int status = 0;
  REQUIRE(::waitpid(child, &status, 0) == child);
  REQUIRE(errText.empty());
  REQUIRE(WIFEXITED(status));
  REQUIRE(WEXITSTATUS(status) == 0);
  std::vector<std::string> lines;
  std::string current;
  for (const char letter : outText) {
    if (letter == '\n') {
      lines.push_back(current);
      current.clear();
    } else {
      current.push_back(letter);
    }
  }
  REQUIRE(lines == std::vector<std::string>{"ignored", "captured", "ignored"});
}
