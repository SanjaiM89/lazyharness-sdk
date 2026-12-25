#pragma once

#include <asio.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::claude::fork {

struct Message {
  std::string uuid;
  std::string type;
  std::optional<schema::Json> message;

  bool operator==(const Message &) const = default;
};

struct Forked {
  std::string sessionId;
};

// The subset of the Claude Agent SDK session functions a fork needs.
struct Sdk {
  std::function<asio::awaitable<std::vector<Message>>(std::string sessionID)> getSessionMessages;
  std::function<asio::awaitable<Forked>(std::string sessionID, std::string upToMessageId)> forkSession;
  std::function<asio::awaitable<void>(std::string sessionId)> deleteSession;
};

struct Result {
  std::string sessionID;
  std::map<std::string, std::string> messages;

  bool operator==(const Result &) const = default;
};

// The SDK gives forked messages fresh UUIDs. Verify the copied prefix before
// mapping checkpoints onto them. Returns nullopt when the source session does
// not contain messageID. Throws when the fork does not preserve the boundary
// or changes the copied conversation, deleting the failed fork first.
asio::awaitable<std::optional<Result>> create(Sdk &sdk, std::string sessionID, std::string messageID);

}  // namespace lazycode::ai::claude_agent::claude::fork
