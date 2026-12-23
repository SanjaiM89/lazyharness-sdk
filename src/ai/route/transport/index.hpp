#pragma once

#include <asio.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "ai/route/auth.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/route/request.hpp"
#include "ai/route/transport/websocket_channel.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"
#include "util/stream.hpp"

// The wire-transport contract: prepare an executable request from a
// protocol's body, then execute it into framed events. HTTP is one transport
// (`transport/http.hpp`); WebSocket is another.
namespace lazycode::ai::route::transport {

// What one transport execution runs on.
struct TransportRuntime {
  executor::Interface http;
};

// What executing a transport yields: the framed response, its HTTP context,
// the framing's accessors and an optional acknowledgement.
template <class Frame>
struct TransportExecution {
  util::Stream<Frame, schema::AIError> frames;
  std::optional<schema::HttpContext> http;
  std::function<std::optional<std::string>(const Frame &)> body;
  std::function<lazycode::schema::Json(const Frame &)> raw;
  // Optional successful-consumption acknowledgement. HTTP leaves this absent.
  std::optional<std::function<asio::awaitable<void>()>> complete;
};

struct TransportExecuteOptions {
  std::optional<WebSocketChannelExecutor> webSocket;
};

// What preparing a transport takes.
struct TransportPrepareInput {
  lazycode::schema::Json body;
  Request request;
  endpoint::Resolved<lazycode::schema::Json, Request> endpoint;
  auth::Definition auth;
  std::function<std::string(const lazycode::schema::Json &)> encodeBody;
  std::optional<std::function<std::map<std::string, std::string>(const Request &)>> headers;
  std::optional<executor::HttpMiddleware> middleware;
  std::optional<WebSocketChannelExecutor> webSocket;
};

// A wire transport: a stable id plus its prepare and execute steps.
template <class Prepared, class Frame>
struct Transport {
  std::string id;
  std::function<lazycode::Result<Prepared, schema::AIError>(const TransportPrepareInput &)> prepare;
  std::function<asio::awaitable<lazycode::Result<TransportExecution<Frame>, schema::AIError>>(
      Prepared prepared, const Request &request, TransportRuntime runtime,
      const TransportExecuteOptions &options)>
      execute;
};

}  // namespace lazycode::ai::route::transport
