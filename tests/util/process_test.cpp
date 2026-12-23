#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <asio.hpp>

#include "platform/spawner.hpp"
#include "util/process.hpp"
#include "util/result.hpp"

namespace {

namespace fs = std::filesystem;

using lazycode::Result;
using lazycode::platform::Command;
using lazycode::platform::CommandOptions;
using lazycode::platform::LinuxSpawner;
using lazycode::util::process::AppProcess;
using lazycode::util::process::AppProcessError;
using lazycode::util::process::requireExitIn;
using lazycode::util::process::requireSuccess;
using lazycode::util::process::RunOptions;
using lazycode::util::process::RunResult;
using lazycode::util::process::RunStreamOptions;

Command shell(const std::string &script, CommandOptions options = {}) {
  return Command{.command = "/bin/sh", .args = {"-c", script}, .options = std::move(options)};
}

std::string readIfExists(const fs::path &path) {
  std::ifstream input(path);
  if (!input) return {};
  std::stringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

// The child writes these files; poll like the upstream test's waitForFile.
std::string waitForFile(const fs::path &path) {
  for (int attempt = 0; attempt < 500; ++attempt) {
    std::string contents = readIfExists(path);
    if (!contents.empty()) return contents;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return {};
}

fs::path tempDirectory(const std::string &name) {
  const fs::path path = fs::temp_directory_path() / (name + "-" + std::to_string(::getpid()));
  std::error_code ignored;
  fs::remove_all(path, ignored);
  fs::create_directories(path);
  return path;
}

// use_future needs a default-constructible result type for its exception
// path; optional wraps results that are not (such as Result and errors).
template <class T>
asio::awaitable<std::optional<T>> asOptional(asio::awaitable<T> inner) {
  co_return std::optional<T>(co_await std::move(inner));
}

template <class Function>
auto runAsync(Function function) {
  asio::io_context context;
  LinuxSpawner spawner(context.get_executor());
  AppProcess process(spawner);
  auto future = asio::co_spawn(context, asOptional(function(process)), asio::use_future);
  context.run();
  return *future.get();
}

// Runs `side` concurrently with the process coroutine, for interruption tests.
template <class Function, class Side>
auto runAsyncWith(Function function, Side side) {
  asio::io_context context;
  LinuxSpawner spawner(context.get_executor());
  AppProcess process(spawner);
  asio::co_spawn(context, side(context.get_executor()), asio::detached);
  auto future = asio::co_spawn(context, asOptional(function(process)), asio::use_future);
  context.run();
  return *future.get();
}

RunOptions optionsWithTimeout(std::chrono::milliseconds timeout) {
  RunOptions options;
  options.timeout = timeout;
  return options;
}

// A child that installs its SIGTERM trap, announces readiness with a rename,
// then idles; the trap records that termination reached it.
std::string settleOnSigterm() {
  return R"(trap 'printf settled > "$SETTLED"; exit 0' TERM; printf "$$" > "$READY.tmp"; mv "$READY.tmp" "$READY"; while :; do sleep 1; done)";
}

std::map<std::string, std::optional<std::string>> signalFiles(const fs::path &ready, const fs::path &settled) {
  return {{"READY", ready.string()}, {"SETTLED", settled.string()}};
}

}  // namespace

TEST_CASE("captures stdout and exit code zero", "[process]") {
  const auto result = runAsync([](AppProcess &process) { return process.run(shell("printf 'hi\\n'")); });
  REQUIRE(result.hasValue());
  REQUIRE(result->exitCode == 0);
  REQUIRE(result->stdoutText == "hi\n");
  REQUIRE_FALSE(result->stdoutTruncated);
  REQUIRE_FALSE(result->stderrTruncated);
}

TEST_CASE("maps command setup failures to AppProcessError", "[process]") {
  const auto result = runAsync([](AppProcess &process) {
    return process.run(Command{.command = "/bin/sh", .options = {.cwd = "/nonexistent/opencode-missing-cwd"}});
  });
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error().command() == "/bin/sh");
}

TEST_CASE("captures stdout and stderr in emission order", "[process]") {
  const auto result = runAsync([](AppProcess &process) {
    RunOptions options;
    options.combineOutput = true;
    return process.run(
        shell(R"(printf 'out 1\n'; sleep 0.1; printf 'err 1\n' >&2; sleep 0.1; printf 'out 2\n')"), options);
  });
  REQUIRE(result.hasValue());
  REQUIRE(result->output == std::optional<std::string>("out 1\nerr 1\nout 2\n"));
  REQUIRE(result->stdoutText.empty());
  REQUIRE(result->stderrText.empty());
}

TEST_CASE("requireSuccess fails on non-zero exit", "[process]") {
  const auto error = runAsync([](AppProcess &process) -> asio::awaitable<AppProcessError> {
    auto result = co_await process.run(shell("exit 1"));
    if (!result) co_return result.error();
    auto checked = requireSuccess(std::move(result).value());
    co_return checked.error();
  });
  REQUIRE(error.exitCode() == std::optional<int>(1));
  REQUIRE(std::string(error.what()).find("Command failed (exit 1)") != std::string::npos);
}

TEST_CASE("requireExitIn allowlists multiple exit codes", "[process]") {
  const auto check = [](AppProcess &process, std::string code) -> asio::awaitable<Result<RunResult, AppProcessError>> {
    auto result = co_await process.run(shell("exit " + code));
    if (!result) co_return result;
    co_return requireExitIn({0, 1}, std::move(result).value());
  };

  const auto zero = runAsync([&](AppProcess &process) { return check(process, "0"); });
  REQUIRE(zero.hasValue());
  REQUIRE(zero->exitCode == 0);

  const auto one = runAsync([&](AppProcess &process) { return check(process, "1"); });
  REQUIRE(one.hasValue());
  REQUIRE(one->exitCode == 1);

  const auto two = runAsync([&](AppProcess &process) { return check(process, "2"); });
  REQUIRE_FALSE(two.hasValue());
  REQUIRE(two.error().exitCode() == std::optional<int>(2));
}

TEST_CASE("truncates stdout when maxOutputBytes is set", "[process]") {
  const auto result = runAsync([](AppProcess &process) {
    RunOptions options;
    options.maxOutputBytes = 5;
    return process.run(shell("printf '0123456789'"), options);
  });
  REQUIRE(result.hasValue());
  REQUIRE(result->exitCode == 0);
  REQUIRE(result->stdoutTruncated);
  REQUIRE_FALSE(result->stderrTruncated);
  REQUIRE(result->stdoutText.size() == 5);
  REQUIRE(result->stdoutText == "01234");
}

TEST_CASE("truncates stderr when maxErrorBytes is set", "[process]") {
  const auto result = runAsync([](AppProcess &process) {
    RunOptions options;
    options.maxErrorBytes = 5;
    return process.run(shell("printf '0123456789' >&2"), options);
  });
  REQUIRE(result.hasValue());
  REQUIRE(result->exitCode == 0);
  REQUIRE_FALSE(result->stdoutTruncated);
  REQUIRE(result->stderrTruncated);
  REQUIRE(result->stderrText.size() == 5);
  REQUIRE(result->stderrText == "01234");
}

TEST_CASE("result includes command description", "[process]") {
  const auto result = runAsync([](AppProcess &process) { return process.run(shell("printf hi")); });
  REQUIRE(result.hasValue());
  REQUIRE(result->command == "/bin/sh -c printf hi");
}

TEST_CASE("timeout cleans up the scoped child process", "[process]") {
  const fs::path directory = tempDirectory("opencode-process-timeout");
  const fs::path ready = directory / "ready";
  const fs::path settled = directory / "settled";

  const auto result = runAsync([&](AppProcess &process) {
    return process.run(shell(settleOnSigterm(), {.env = signalFiles(ready, settled)}),
                       optionsWithTimeout(std::chrono::milliseconds(250)));
  });

  REQUIRE_FALSE(result.hasValue());
  REQUIRE(waitForFile(ready).find_first_not_of("0123456789") == std::string::npos);
  REQUIRE(waitForFile(settled) == "settled");
  std::error_code ignored;
  fs::remove_all(directory, ignored);
}

TEST_CASE("fiber interruption cleans up the scoped child process after readiness", "[process]") {
  const fs::path directory = tempDirectory("opencode-process-interrupt");
  const fs::path ready = directory / "ready";
  const fs::path settled = directory / "settled";
  std::stop_source source;

  const auto result = runAsyncWith(
      [&](AppProcess &process) {
        RunOptions options;
        options.signal = source.get_token();
        return process.run(shell(settleOnSigterm(), {.env = signalFiles(ready, settled)}), options);
      },
      [&](asio::any_io_executor executor) -> asio::awaitable<void> {
        asio::steady_timer timer(executor);
        while (readIfExists(ready).empty()) {
          timer.expires_after(std::chrono::milliseconds(10));
          std::error_code ignored;
          co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
        }
        source.request_stop();
      });

  REQUIRE_FALSE(result.hasValue());
  REQUIRE(waitForFile(settled) == "settled");
  std::error_code ignored;
  fs::remove_all(directory, ignored);
}

TEST_CASE("feeds a string to stdin and returns it on stdout", "[process]") {
  const auto result = runAsync([](AppProcess &process) {
    RunOptions options;
    options.stdinText = "hello";
    return process.run(Command{.command = "/bin/cat"}, options);
  });
  REQUIRE(result.hasValue());
  REQUIRE(result->exitCode == 0);
  REQUIRE(result->stdoutText == "hello");
}

TEST_CASE("feeds a Uint8Array to stdin", "[process]") {
  const auto result = runAsync([](AppProcess &process) {
    RunOptions options;
    options.stdinText = std::string("bytes");
    return process.run(Command{.command = "/bin/cat"}, options);
  });
  REQUIRE(result.hasValue());
  REQUIRE(result->exitCode == 0);
  REQUIRE(result->stdoutText == "bytes");
}

TEST_CASE("feeds a Stream of Uint8Array chunks to stdin", "[process]") {
  const std::vector<std::string> chunks = {"one", "-two", "-three"};
  size_t index = 0;
  const auto result = runAsync([&](AppProcess &process) {
    RunOptions options;
    options.stdinStream = [&]() -> std::optional<std::string> {
      if (index >= chunks.size()) return std::nullopt;
      return chunks[index++];
    };
    return process.run(Command{.command = "/bin/cat"}, options);
  });
  REQUIRE(result.hasValue());
  REQUIRE(result->exitCode == 0);
  REQUIRE(result->stdoutText == "one-two-three");
}

TEST_CASE("completes correctly with empty input", "[process]") {
  const auto result = runAsync([](AppProcess &process) {
    RunOptions options;
    options.stdinText = "";
    return process.run(Command{.command = "/bin/cat"}, options);
  });
  REQUIRE(result.hasValue());
  REQUIRE(result->exitCode == 0);
  REQUIRE(result->stdoutText.empty());
}

TEST_CASE("carries existing Command options like env", "[process]") {
  const auto result = runAsync([](AppProcess &process) {
    RunOptions options;
    options.stdinText = "payload";
    Command command = shell(R"(printf '%s:' "$FEED"; cat)");
    command.options.env = std::map<std::string, std::optional<std::string>>{{"FEED", "envset"}};
    command.options.extendEnv = true;
    return process.run(command, options);
  });
  REQUIRE(result.hasValue());
  REQUIRE(result->exitCode == 0);
  REQUIRE(result->stdoutText == "envset:payload");
}

TEST_CASE("maps streaming command setup failures to AppProcessError", "[process]") {
  const auto result = runAsync([](AppProcess &process) {
    return process.runStream(Command{.command = "/bin/sh", .options = {.cwd = "/nonexistent/opencode-missing-cwd"}},
                             {}, [](const std::string &) {});
  });
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error().command() == "/bin/sh");
}

TEST_CASE("emits lines incrementally and ends cleanly on exit 0", "[process]") {
  std::vector<std::string> lines;
  const auto result = runAsync([&](AppProcess &process) {
    return process.runStream(shell("printf 'one\\ntwo\\nthree\\n'"), {},
                             [&](const std::string &line) { lines.push_back(line); });
  });
  REQUIRE(result.hasValue());
  REQUIRE(lines == std::vector<std::string>{"one", "two", "three"});
}

TEST_CASE("okExitCodes determines whether a non-zero exit fails the stream", "[process]") {
  std::vector<std::string> allowedLines;
  RunStreamOptions options;
  options.okExitCodes = std::vector<int>{0, 1};
  const auto allowed = runAsync([&](AppProcess &process) {
    return process.runStream(shell("printf 'only\\n'; exit 1"), options,
                             [&](const std::string &line) { allowedLines.push_back(line); });
  });
  REQUIRE(allowed.hasValue());
  REQUIRE(allowedLines == std::vector<std::string>{"only"});

  const auto error = runAsync([&](AppProcess &process) {
    return process.runStream(shell("printf 'a\\n'; exit 2"), options, [](const std::string &) {});
  });
  REQUIRE_FALSE(error.hasValue());
}

TEST_CASE("includes stderr in output while retaining capped failure diagnostics", "[process]") {
  std::vector<std::string> lines;
  RunStreamOptions options;
  options.includeStderr = true;
  options.maxErrorBytes = 20;
  options.okExitCodes = std::vector<int>{0};
  const auto result = runAsync([&](AppProcess &process) {
    return process.runStream(
        shell(
            R"(printf 'stdout-line\n'; printf 'stderr-line\n' >&2; printf 'diagnostic-tail\n' >&2; exit 2)"),
        options, [&](const std::string &line) { lines.push_back(line); });
  });
  std::sort(lines.begin(), lines.end());
  REQUIRE(lines == std::vector<std::string>{"diagnostic-tail", "stderr-line", "stdout-line"});
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error().stderrText() == std::optional<std::string>("stderr-line\ndiagnost"));
}

TEST_CASE("without okExitCodes, never fails on exit code", "[process]") {
  std::vector<std::string> lines;
  const auto result = runAsync([&](AppProcess &process) {
    return process.runStream(shell("printf 'only\\n'; exit 7"), {},
                             [&](const std::string &line) { lines.push_back(line); });
  });
  REQUIRE(result.hasValue());
  REQUIRE(lines == std::vector<std::string>{"only"});
}

TEST_CASE("AbortSignal interrupts the stream", "[process]") {
  std::stop_source source;
  source.request_stop();
  RunStreamOptions options;
  options.signal = source.get_token();
  const auto result = runAsync([&](AppProcess &process) {
    return process.runStream(shell("while :; do sleep 1; done"), options, [](const std::string &) {});
  });
  REQUIRE_FALSE(result.hasValue());
}
