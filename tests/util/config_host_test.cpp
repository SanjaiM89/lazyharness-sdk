#include <catch2/catch_test_macros.hpp>

#include <pwd.h>
#include <unistd.h>

#include <optional>
#include <string>

#include "util/config_host.hpp"

using namespace lazycode::util::config_host;

TEST_CASE("reads the Config value from reg.exe output", "[config-host]") {
  REQUIRE(parseRegistryConfig(
              "\r\nHKEY_LOCAL_MACHINE\\SOFTWARE\\Policies\\opencode\r\n"
              "    Config    REG_SZ    {\r\n  \"share\": \"disabled\"\r\n}\r\n\r\n") ==
          std::optional<std::string>("{\r\n  \"share\": \"disabled\"\r\n}"));
  REQUIRE_FALSE(parseRegistryConfig("").has_value());
}

TEST_CASE("ConfigHost keeps embedded whitespace and trims only trailing whitespace", "[config-host]") {
  const std::string output =
      "HKEY_LOCAL_MACHINE\\SOFTWARE\\Policies\\opencode\r\n"
      "    Config    REG_SZ    line one\r\n  line two  \t\n\r\n";
  REQUIRE(parseRegistryConfig(output) == std::optional<std::string>("line one\r\n  line two"));
  REQUIRE_FALSE(parseRegistryConfig("    Config    REG_SZ   {\"share\":\"disabled\"}").has_value());
  REQUIRE_FALSE(parseRegistryConfig("    Config    REG_DWORD    0").has_value());
  REQUIRE_FALSE(parseRegistryConfig("  Config REG_SZ  x").has_value());
  REQUIRE(parseRegistryConfig("a\n   Config   REG_SZ    {}\n") == std::optional<std::string>("{}"));
}

TEST_CASE("ConfigHost reports the portable Windows directory and effective user", "[config-host]") {
  REQUIRE(windowsDirectory() == "C:\\Windows");
  const struct passwd *entry = ::getpwuid(::geteuid());
  REQUIRE(entry != nullptr);
  REQUIRE(userName() == entry->pw_name);
}

TEST_CASE("ConfigHost registry query runs reg.exe and maps a missing policy to absent", "[config-host]") {
  class FakeChild final : public lazycode::platform::ChildProcess {
   public:
    std::string output;
    int exitCode = 0;
    bool waited = false;

    int pid() const override { return 1; }
    bool running() const override { return !waited; }
    asio::awaitable<lazycode::Result<void, std::string>> writeStdin(std::string_view) override {
      co_return lazycode::Result<void, std::string>::ok();
    }
    void closeStdin() override {}
    asio::awaitable<lazycode::Result<std::string, std::string>> readStdout() override {
      if (output.empty()) co_return lazycode::Result<std::string, std::string>::ok(std::string());
      std::string chunk = std::move(output);
      output.clear();
      co_return lazycode::Result<std::string, std::string>::ok(std::move(chunk));
    }
    asio::awaitable<lazycode::Result<std::string, std::string>> readStderr() override {
      co_return lazycode::Result<std::string, std::string>::ok(std::string());
    }
    asio::awaitable<lazycode::platform::ExitStatus> wait() override {
      waited = true;
      co_return lazycode::platform::ExitStatus{.code = exitCode, .signal = std::nullopt};
    }
    void kill(int) override {}
    asio::awaitable<void> terminate(std::chrono::milliseconds) override { co_return; }
    void unref() override {}
  };

  struct FakeSpawner final : lazycode::platform::Spawner {
    std::shared_ptr<FakeChild> child = std::make_shared<FakeChild>();
    lazycode::platform::Command last;
    asio::awaitable<lazycode::Result<std::shared_ptr<lazycode::platform::ChildProcess>, std::string>> spawn(
        const lazycode::platform::Command &command) override {
      last = command;
      co_return lazycode::Result<std::shared_ptr<lazycode::platform::ChildProcess>, std::string>::ok(child);
    }
  };

  asio::io_context context;
  FakeSpawner spawner;
  spawner.child->output = "    Config    REG_SZ    {\"share\":\"disabled\"}\r\n";
  auto result = asio::co_spawn(context, registryConfig(spawner), asio::use_future);
  context.run();
  const auto value = result.get();
  REQUIRE(value.hasValue());
  REQUIRE(value.value() == std::optional<std::string>("{\"share\":\"disabled\"}"));
  REQUIRE(spawner.last.command == "C:\\Windows\\System32\\reg.exe");
  REQUIRE(spawner.last.args ==
          std::vector<std::string>{"query", "HKLM\\SOFTWARE\\Policies\\opencode", "/v", "Config", "/reg:64"});

  asio::io_context exitContext;
  FakeSpawner exitSpawner;
  exitSpawner.child->exitCode = 1;
  auto exitResult = asio::co_spawn(exitContext, registryConfig(exitSpawner), asio::use_future);
  exitContext.run();
  const auto missing = exitResult.get();
  REQUIRE(missing.hasValue());
  REQUIRE_FALSE(missing.value().has_value());
}
