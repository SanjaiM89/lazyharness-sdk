#pragma once

#include <asio.hpp>

#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "ai/headers.hpp"
#include "ai/route/request.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"
#include "util/stream.hpp"

// One WebSocket channel: a protocol drives the conversation, the executor owns
// the connection. Upstream's observation union is a tagged record here.
namespace lazycode::ai::route::transport {

// A saved spot in a channel's conversation, so a reconnect can resume.
struct ChannelCheckpoint {
  std::string protocol;
  lazycode::schema::Json value;

  bool operator==(const ChannelCheckpoint &) const = default;
};

// The message a driver sends to open (or resume) a channel.
struct ChannelCreate {
  enum class Mode { full, incremental };

  std::string message;
  Mode mode = Mode::full;

  bool operator==(const ChannelCreate &) const = default;
};

// One observation of a channel frame.
struct ChannelObservation {
  enum class Type { frame, completed, incomplete, providerFailure, rejected };
  enum class Recovery { retryFull, rotateAndRetryFull };

  Type type = Type::frame;
  std::string frame;
  std::optional<ChannelCheckpoint> checkpoint;
  std::optional<schema::AIError> error;
  std::optional<Recovery> recovery;

  static ChannelObservation ofFrame(std::string frame);
  static ChannelObservation completed(std::string frame,
                                      std::optional<ChannelCheckpoint> checkpoint = std::nullopt);
  static ChannelObservation incomplete(std::string frame);
  static ChannelObservation providerFailure(schema::AIError error);
  static ChannelObservation rejected(schema::AIError error, Recovery recovery);

  bool operator==(const ChannelObservation &) const = default;
};

// What a protocol contributes to a channel: how to create it and how to read
// its frames.
struct WebSocketChannelDriver {
  std::function<asio::awaitable<lazycode::Result<ChannelCreate, schema::AIError>>(
      const std::optional<ChannelCheckpoint> &)>
      create;
  std::function<asio::awaitable<lazycode::Result<ChannelObservation, schema::AIError>>(
      const ChannelCreate &, const std::string &frame)>
      observe;
};

// One channel exchange: where to connect, what to fall back to, the driver and
// the request being sent.
struct WebSocketChannelExchange {
  struct Connect {
    std::string url;
    Headers headers;
    // Provider-safe connection age after which the executor should reconnect
    // before sending.
    std::optional<double> rotateAfterMs;
  };

  Connect connect;
  std::function<util::Stream<std::string, schema::AIError>()> fallback;
  WebSocketChannelDriver driver;
  std::optional<Request> request;
};

// What an executed channel yields.
struct WebSocketChannelExecution {
  util::Stream<std::string, schema::AIError> frames;
  std::optional<schema::HttpContext> http;
  // Commits staged state after the decoded Route stream ends successfully.
  std::function<asio::awaitable<void>()> complete;
};

// Runs one channel exchange.
struct WebSocketChannelExecutor {
  std::function<asio::awaitable<lazycode::Result<WebSocketChannelExecution, schema::AIError>>(
      const WebSocketChannelExchange &)>
      execute;
};

}  // namespace lazycode::ai::route::transport
