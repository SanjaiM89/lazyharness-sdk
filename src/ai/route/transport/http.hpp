#pragma once

#include <optional>
#include <utility>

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

}  // namespace lazycode::ai::route::transport
