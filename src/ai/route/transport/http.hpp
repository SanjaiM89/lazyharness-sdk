#pragma once

#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include <asio.hpp>

#include "ai/route/executor_service.hpp"
#include "ai/route/framing.hpp"
#include "ai/route/send.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// The HTTP/JSON transport: prepare an executable request with its framing.
// Execution needs the streaming HTTP client and is not ported yet.
namespace lazycode::ai::route::transport {

template <class Frame>
struct HttpPrepared {
  executor::HttpRequest request;
  framing::Definition<Frame> framing;
  std::optional<executor::HttpMiddleware> middleware;
};

// What executing a transport yields: the framed response, its HTTP context
// and the framing's own accessors.
template <class Frame>
struct TransportExecution {
  util::Stream<Frame, schema::AIError> frames;
  std::optional<schema::HttpContext> http;
  std::function<std::optional<std::string>(const Frame &)> body;
  std::function<lazycode::schema::Json(const Frame &)> raw;
};

// The prepared request for one JSON call: endpoint URL, overlaid body,
// authorized headers, framing and middleware.
template <class Request, class Frame>
lazycode::Result<HttpPrepared<Frame>, schema::AIError> prepareHttpJson(
    const send::JsonPartsInput<Request> &input, framing::Definition<Frame> framing,
    std::optional<executor::HttpMiddleware> middleware = std::nullopt) {
  auto request = send::prepareJson(input);
  if (!request) return lazycode::Result<HttpPrepared<Frame>, schema::AIError>::err(request.error());
  return lazycode::Result<HttpPrepared<Frame>, schema::AIError>::ok(
      HttpPrepared<Frame>{std::move(request).value(), std::move(framing), std::move(middleware)});
}

// Sends a prepared request through `http` and frames the response stream.
template <class Frame>
asio::awaitable<lazycode::Result<TransportExecution<Frame>, schema::AIError>> executeHttpJson(
    const HttpPrepared<Frame> &prepared, executor::Interface http) {
  using Outcome = lazycode::Result<TransportExecution<Frame>, schema::AIError>;
  const executor::HttpMiddleware middleware = prepared.middleware.value_or(executor::HttpMiddleware{});
  auto response = co_await http.execute(prepared.request, middleware, executor::ExecuteOptions{});
  if (!response) co_return Outcome::err(std::move(response).error());
  TransportExecution<Frame> execution;
  execution.frames = prepared.framing.frame(executor::responseStream(response.value()));
  execution.http = executor::responseHttp(response.value());
  execution.body = prepared.framing.body;
  execution.raw = prepared.framing.raw;
  co_return Outcome::ok(std::move(execution));
}

}  // namespace lazycode::ai::route::transport
