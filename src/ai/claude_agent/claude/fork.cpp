#include "ai/claude_agent/claude/fork.hpp"

#include <cstddef>
#include <exception>
#include <stdexcept>

namespace lazycode::ai::claude_agent::claude::fork {

asio::awaitable<std::optional<Result>> create(Sdk &sdk, std::string sessionID,
                                              std::string messageID) {
  auto source = co_await sdk.getSessionMessages(sessionID);
  std::optional<std::size_t> end;
  for (std::size_t i = 0; i < source.size(); ++i) {
    if (source[i].uuid == messageID) {
      end = i;
      break;
    }
  }
  if (!end) co_return std::nullopt;

  auto forked = co_await sdk.forkSession(sessionID, messageID);
  Result result;
  std::exception_ptr failure;
  try {
    auto copied = co_await sdk.getSessionMessages(forked.sessionId);
    if (copied.size() != *end + 1) {
      throw std::runtime_error("Claude fork did not preserve the requested history boundary");
    }
    result.sessionID = forked.sessionId;
    for (std::size_t i = 0; i < copied.size(); ++i) {
      const auto &before = source[i];
      const auto &after = copied[i];
      if (before.type != after.type || before.message != after.message) {
        throw std::runtime_error("Claude fork changed the copied conversation");
      }
      result.messages[before.uuid] = after.uuid;
    }
  } catch (...) {
    failure = std::current_exception();
  }
  if (failure) {
    co_await sdk.deleteSession(forked.sessionId);
    std::rethrow_exception(failure);
  }
  co_return result;
}

}  // namespace lazycode::ai::claude_agent::claude::fork
