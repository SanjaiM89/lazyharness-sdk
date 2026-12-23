#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include <asio.hpp>

#include "ai/route/executor_service.hpp"
#include "ai/route/framing.hpp"
#include "ai/route/send.hpp"
#include "ai/route/transport/index.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// The HTTP/JSON transport: a prepared request plus its framing, executed
// through the executor contract.
namespace lazycode::ai::route::transport {

using executor::HttpMiddleware;

template <class Frame>
struct HttpPrepared {
  executor::HttpRequest request;
  framing::Definition<Frame> framing;
  std::optional<HttpMiddleware> middleware;
};

template <class Frame>
struct HttpJsonInput {
  framing::Definition<Frame> framing;
};

template <class Frame>
struct HttpJsonPatch {
  std::optional<framing::Definition<Frame>> framing;
};

// A JSON-over-HTTP transport that can be re-derived with a patch.
template <class Frame>
struct HttpJsonTransport {
  Transport<HttpPrepared<Frame>, Frame> transport;
  std::function<HttpJsonTransport(const HttpJsonPatch<Frame> &)> with;
};

// The prepared request for one JSON call: endpoint URL, overlaid body,
// authorized headers, framing and middleware.
template <class Request, class Frame>
lazycode::Result<HttpPrepared<Frame>, schema::AIError> prepareHttpJson(
    const send::JsonPartsInput<Request> &input, framing::Definition<Frame> framing,
    std::optional<HttpMiddleware> middleware = std::nullopt) {
  auto request = send::prepareJson(input);
  if (!request) return lazycode::Result<HttpPrepared<Frame>, schema::AIError>::err(request.error());
  return lazycode::Result<HttpPrepared<Frame>, schema::AIError>::ok(
      HttpPrepared<Frame>{std::move(request).value(), std::move(framing), std::move(middleware)});
}

// Sends a prepared request through `http` with the request's TLS and timeout
// applied, then frames the response stream.
template <class Frame>
asio::awaitable<lazycode::Result<TransportExecution<Frame>, schema::AIError>> executeHttpJson(
    const HttpPrepared<Frame> &prepared, executor::Interface http, const Request &request = Request{}) {
  using Outcome = lazycode::Result<TransportExecution<Frame>, schema::AIError>;
  const executor::Execute execute = send::execute(http.execute, request.http);
  auto response = co_await execute(prepared.request, prepared.middleware.value_or(HttpMiddleware{}),
                                   executor::ExecuteOptions{});
  if (!response) co_return Outcome::err(std::move(response).error());
  TransportExecution<Frame> execution;
  execution.frames = prepared.framing.frame(executor::responseStream(response.value()));
  execution.http = executor::responseHttp(response.value());
  execution.body = prepared.framing.body;
  execution.raw = prepared.framing.raw;
  co_return Outcome::ok(std::move(execution));
}

// The transport record for a framing: prepare through `Send.prepareJson` and
// execute through the executor.
template <class Frame>
HttpJsonTransport<Frame> httpJson(const HttpJsonInput<Frame> &input) {
  HttpJsonTransport<Frame> out;
  out.transport.id = "http-json";
  out.with = [input](const HttpJsonPatch<Frame> &patch) {
    HttpJsonInput<Frame> next = input;
    if (patch.framing) next.framing = *patch.framing;
    return httpJson(next);
  };
  out.transport.prepare = [framing = input.framing](
                              const TransportPrepareInput &prepareInput)
      -> lazycode::Result<HttpPrepared<Frame>, schema::AIError> {
    send::JsonPartsInput<Request> parts;
    parts.body = prepareInput.body;
    parts.request = prepareInput.request;
    parts.endpoint = prepareInput.endpoint;
    parts.auth = prepareInput.auth;
    parts.encodeBody = prepareInput.encodeBody;
    if (prepareInput.headers) parts.headers = *prepareInput.headers;
    return prepareHttpJson(parts, framing, prepareInput.middleware);
  };
  out.transport.execute = [](HttpPrepared<Frame> prepared, const Request &request, TransportRuntime runtime,
                             const TransportExecuteOptions &) -> asio::awaitable<
      lazycode::Result<TransportExecution<Frame>, schema::AIError>> {
    co_return co_await executeHttpJson(prepared, runtime.http, request);
  };
  return out;
}

// The SSE JSON transport: `httpJson` with SSE framing.
template <class Body>
HttpJsonTransport<std::string> sseJson() {
  return httpJson<std::string>(HttpJsonInput<std::string>{framing::sse});
}

}  // namespace lazycode::ai::route::transport
