#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "schema/pty_process.hpp"

using namespace lazycode::schema::pty_process;

namespace {

struct FakeProc : Proc {
  std::int64_t processId = 42;
  std::vector<std::string> writes;
  std::vector<std::pair<int, int>> resizes;
  std::vector<std::optional<std::string>> kills;
  std::function<void(const std::string &)> dataListener;
  std::function<void(const Exit &)> exitListener;
  int disposeCalls = 0;

  std::int64_t pid() const override { return processId; }
  Disp onData(const std::function<void(const std::string &)> &listener) override {
    dataListener = listener;
    return Disp{[this] { ++disposeCalls; }};
  }
  Disp onExit(const std::function<void(const Exit &)> &listener) override {
    exitListener = listener;
    return Disp{[this] { ++disposeCalls; }};
  }
  void write(const std::string &data) override { writes.push_back(data); }
  void resize(int cols, int rows) override { resizes.emplace_back(cols, rows); }
  void kill(const std::optional<std::string> &signal) override { kills.push_back(signal); }
};

struct FakeNodeBinding : NodeBinding {
  std::string file;
  std::vector<std::string> args;
  NodeSpawnOptions options;
  std::shared_ptr<FakeProc> proc = std::make_shared<FakeProc>();
  int spawns = 0;

  std::shared_ptr<Proc> spawn(const std::string &spawnFile, const std::vector<std::string> &spawnArgs,
                              const NodeSpawnOptions &spawnOptions) override {
    ++spawns;
    file = spawnFile;
    args = spawnArgs;
    options = spawnOptions;
    return proc;
  }
};

struct FakeBunBinding : BunBinding {
  std::string file;
  std::vector<std::string> args;
  Opts options;
  std::shared_ptr<FakeProc> proc = std::make_shared<FakeProc>();
  int spawns = 0;

  std::shared_ptr<Proc> spawn(const std::string &spawnFile, const std::vector<std::string> &spawnArgs,
                              const Opts &spawnOptions) override {
    ++spawns;
    file = spawnFile;
    args = spawnArgs;
    options = spawnOptions;
    return proc;
  }
};

struct FakeConsoleLibrary : ConsoleLibrary {
  std::int32_t handlerResult = 1;
  std::uint32_t errorCode = 0;
  int handlerCalls = 0;
  int closeCalls = 0;

  std::int32_t setConsoleCtrlHandler() override {
    ++handlerCalls;
    return handlerResult;
  }
  std::uint32_t lastError() override { return errorCode; }
  void close() override { ++closeCalls; }
};

}  // namespace

TEST_CASE("pty process node binding resolves module and conpty options", "[pty-process]") {
  CHECK(nodePtyModule(std::nullopt) == "@lydell/node-pty");
  CHECK(nodePtyModule(std::string("/custom/node-pty")) == "/custom/node-pty");
  CHECK(nodePtyModule(std::string("")) == "");

  FakeNodeBinding binding;
  const Opts opts{"xterm-256color", 80, 24, "/tmp", std::map<std::string, std::string>{{"TERM", "xterm-256color"}}};

  auto proc = spawnNode(binding, "/bin/sh", {"-l"}, opts, true, true);
  REQUIRE(binding.spawns == 1);
  CHECK(binding.file == "/bin/sh");
  CHECK(binding.args == std::vector<std::string>{"-l"});
  CHECK(binding.options.opts == opts);
  CHECK(binding.options.useConptyDll);

  spawnNode(binding, "/bin/sh", {}, opts, true, false);
  CHECK_FALSE(binding.options.useConptyDll);
  spawnNode(binding, "/bin/sh", {}, opts, false, true);
  CHECK_FALSE(binding.options.useConptyDll);

  REQUIRE(proc->pid() == 42);
  proc->write("ls\n");
  proc->resize(120, 40);
  proc->kill("SIGTERM");
  proc->kill();
  CHECK(binding.proc->writes == std::vector<std::string>{"ls\n"});
  CHECK(binding.proc->resizes == std::vector<std::pair<int, int>>{{120, 40}});
  CHECK(binding.proc->kills ==
        std::vector<std::optional<std::string>>{std::optional<std::string>("SIGTERM"), std::nullopt});

  std::string received;
  auto data = proc->onData([&](const std::string &chunk) { received += chunk; });
  binding.proc->dataListener("hello");
  CHECK(received == "hello");
  bool exited = false;
  auto exit = proc->onExit([&](const Exit &event) { exited = event.exitCode == 3; });
  binding.proc->exitListener(Exit{3, std::nullopt});
  CHECK(exited);
  data.dispose();
  exit.dispose();
  CHECK(binding.proc->disposeCalls == 2);
}

TEST_CASE("pty process bun startup clears Windows Ctrl+C handling and forwards spawns", "[pty-process]") {
  FakeConsoleLibrary library;
  initializeBun(false, library);
  CHECK(library.handlerCalls == 0);
  CHECK(library.closeCalls == 0);

  initializeBun(true, library);
  CHECK(library.handlerCalls == 1);
  CHECK(library.closeCalls == 1);

  library.handlerResult = 0;
  library.errorCode = 5;
  try {
    initializeBun(true, library);
    FAIL("expected console handler failure");
  } catch (const std::runtime_error &error) {
    CHECK(std::string(error.what()) == "Failed to enable PTY Ctrl+C handling: Windows error 5");
  }
  CHECK(library.handlerCalls == 2);
  CHECK(library.closeCalls == 2);

  FakeBunBinding binding;
  const Opts opts{"xterm-256color", 100, 30, "/work", std::nullopt};
  auto proc = spawnBun(binding, "/bin/cat", {"-u"}, opts);
  REQUIRE(binding.spawns == 1);
  CHECK(binding.file == "/bin/cat");
  CHECK(binding.args == std::vector<std::string>{"-u"});
  CHECK(binding.options == opts);
  proc->write("input");
  CHECK(binding.proc->writes == std::vector<std::string>{"input"});
}

TEST_CASE("pty process workerd spawn rejects with runtime unavailable message", "[pty-process]") {
  try {
    (void)spawnWorkerd();
    FAIL("expected workerd spawn to throw");
  } catch (const std::runtime_error &error) {
    CHECK(std::string(error.what()) == "Pseudo-terminals are unavailable on the workerd runtime");
  }
}
