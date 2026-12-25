#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <asio.hpp>

#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "ai/claude_agent/claude/fork.hpp"
#include "schema/codec.hpp"
#include "support/awaitable.hpp"

using namespace lazycode::ai::claude_agent::claude;
using lazycode::schema::Json;

namespace {

fork::Message message(std::string uuid, std::string type, Json body) {
  return fork::Message{std::move(uuid), std::move(type), std::move(body)};
}

}  // namespace

TEST_CASE("claude fork verifies the copied prefix and maps fresh message IDs", "[claude-agent-fork]") {
  const std::vector<fork::Message> sourceMessages = {
      message("source-1", "user", Json{{"role", "user"}, {"content", "first"}}),
      message("source-2", "assistant", Json{{"role", "assistant"}, {"content", "second"}}),
      message("source-3", "user", Json{{"role", "user"}, {"content", "after"}}),
  };
  const std::vector<fork::Message> copiedMessages = {
      message("copy-1", "user", Json{{"role", "user"}, {"content", "first"}}),
      message("copy-2", "assistant", Json{{"role", "assistant"}, {"content", "second"}}),
  };

  bool deleted = false;
  fork::Sdk sdk;
  sdk.getSessionMessages = [&](std::string sessionID) -> asio::awaitable<std::vector<fork::Message>> {
    co_return sessionID == "source" ? sourceMessages : copiedMessages;
  };
  sdk.forkSession = [](std::string sessionID,
                       std::string upTo) -> asio::awaitable<fork::Forked> {
    REQUIRE(sessionID == "source");
    REQUIRE(upTo == "source-2");
    co_return fork::Forked{"forked"};
  };
  sdk.deleteSession = [&](std::string) -> asio::awaitable<void> {
    deleted = true;
    co_return;
  };

  const auto result = runAwaitable(fork::create(sdk, "source", "source-2"));
  REQUIRE(result.has_value());
  REQUIRE(result->sessionID == "forked");
  REQUIRE(result->messages == std::map<std::string, std::string>{
                                   {"source-1", "copy-1"},
                                   {"source-2", "copy-2"},
                               });
  REQUIRE_FALSE(deleted);
}

TEST_CASE("claude fork returns nullopt when the requested boundary is missing", "[claude-agent-fork]") {
  bool forked = false;
  fork::Sdk sdk;
  sdk.getSessionMessages = [](std::string) -> asio::awaitable<std::vector<fork::Message>> {
    co_return std::vector<fork::Message>{message("source-1", "user", Json{{"role", "user"}})};
  };
  sdk.forkSession = [&](std::string, std::string) -> asio::awaitable<fork::Forked> {
    forked = true;
    co_return fork::Forked{"forked"};
  };
  sdk.deleteSession = [](std::string) -> asio::awaitable<void> { co_return; };

  REQUIRE_FALSE(runAwaitable(fork::create(sdk, "source", "missing")).has_value());
  REQUIRE_FALSE(forked);
}

TEST_CASE("claude fork deletes the fork when the copied boundary does not match", "[claude-agent-fork]") {
  const std::vector<fork::Message> sourceMessages = {
      message("source-1", "user", Json{{"role", "user"}, {"content", "first"}}),
      message("source-2", "assistant", Json{{"role", "assistant"}, {"content", "second"}}),
  };
  const std::vector<fork::Message> copiedMessages = {
      message("copy-1", "user", Json{{"role", "user"}, {"content", "first"}}),
  };
  bool forkDeleted = false;

  fork::Sdk sdk;
  sdk.getSessionMessages = [&](std::string sessionID) -> asio::awaitable<std::vector<fork::Message>> {
    if (sessionID == "source") co_return sourceMessages;
    co_return copiedMessages;
  };
  sdk.forkSession = [](std::string, std::string) -> asio::awaitable<fork::Forked> {
    co_return fork::Forked{"forked"};
  };
  sdk.deleteSession = [&](std::string sessionID) -> asio::awaitable<void> {
    REQUIRE(sessionID == "forked");
    forkDeleted = true;
    co_return;
  };

  REQUIRE_THROWS_WITH(runAwaitable(fork::create(sdk, "source", "source-2")),
                      "Claude fork did not preserve the requested history boundary");
  REQUIRE(forkDeleted);
}

TEST_CASE("claude fork deletes the fork when the copied conversation changed", "[claude-agent-fork]") {
  const std::vector<fork::Message> sourceMessages = {
      message("source-1", "user", Json{{"role", "user"}, {"content", "first"}}),
      message("source-2", "assistant", Json{{"role", "assistant"}, {"content", "second"}}),
  };
  bool forkDeleted = false;

  fork::Sdk sdk;
  sdk.getSessionMessages = [&](std::string sessionID) -> asio::awaitable<std::vector<fork::Message>> {
    if (sessionID == "source") co_return sourceMessages;
    co_return std::vector<fork::Message>{
        message("copy-1", "user", Json{{"role", "user"}, {"content", "first"}}),
        message("copy-2", "assistant", Json{{"role", "assistant"}, {"content", "changed"}}),
    };
  };
  sdk.forkSession = [](std::string, std::string) -> asio::awaitable<fork::Forked> {
    co_return fork::Forked{"forked"};
  };
  sdk.deleteSession = [&](std::string sessionID) -> asio::awaitable<void> {
    REQUIRE(sessionID == "forked");
    forkDeleted = true;
    co_return;
  };

  REQUIRE_THROWS_WITH(runAwaitable(fork::create(sdk, "source", "source-2")),
                      "Claude fork changed the copied conversation");
  REQUIRE(forkDeleted);
}
