#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>

#include "ai/headers.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/executor.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/route/endpoint.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

namespace lazycode::ai::route::send {

using Json = lazycode::schema::Json;

// A prepared request body: the JSON to send and its encoded text.
struct BodyOverlay {
  Json jsonBody;
  std::string bodyText;

  bool operator==(const BodyOverlay &) const = default;
};

// The request body with `http.body` overlaid, like upstream: without an
// overlay the body is encoded as is; an overlay requires a JSON object body
// and deep-merges over it (the overlay wins). Upstream bodies are generic, the
// port keeps them as JSON records.
lazycode::Result<BodyOverlay, schema::AIError> bodyWithOverlay(
    const Json &body, const std::optional<Json> &overlay,
    const std::function<std::string(const Json &)> &encodeBody);

// What preparing one JSON request takes. Bodies are JSON records in the port.
template <class Request>
struct JsonPartsInput {
  Json body;
  Request request;
  endpoint::Resolved<Json, Request> endpoint;
  auth::Definition auth;
  std::function<std::string(const Json &)> encodeBody;
  std::function<std::map<std::string, std::string>(const Request &)> headers;
};

struct JsonRequestParts {
  std::string url;
  Json jsonBody;
  std::string bodyText;
  Headers headers;
  std::optional<schema::RequestEncoding> encoding;
};

// The URL (endpoint plus request query), the overlaid body and its text, and
// the authorized headers (request headers win over the callback's).
template <class Request>
lazycode::Result<JsonRequestParts, schema::AIError> jsonParts(const JsonPartsInput<Request> &input) {
  using Outcome = lazycode::Result<JsonRequestParts, schema::AIError>;
  const auto rendered =
      endpoint::render(input.endpoint, endpoint::EndpointInput<Json, Request>{input.request, input.body});
  if (!rendered) return Outcome::err(rendered.error());

  std::map<std::string, endpoint::QueryValues> query;
  if (input.request.http && input.request.http->query.has_value()) {
    for (const auto &[key, value] : *input.request.http->query) query[key] = value;
  }
  const std::string url = endpoint::applyQuery(rendered.value(), query).toString();

  const auto body =
      bodyWithOverlay(input.body, input.request.http ? input.request.http->body : std::nullopt, input.encodeBody);
  if (!body) return Outcome::err(body.error());

  std::map<std::string, std::string> merged;
  if (input.headers) merged = input.headers(input.request);
  if (input.request.http && input.request.http->headers.has_value()) {
    for (const auto &[key, value] : *input.request.http->headers) merged[key] = value;
  }

  auth::AuthInput authInput;
  if (input.request.http) authInput.http = schema::HttpOptions(*input.request.http);
  authInput.method = "POST";
  authInput.url = url;
  authInput.body = body.value().bodyText;
  authInput.headers = Headers(std::move(merged));
  const auto authorized = auth::toEffect(input.auth)(authInput);
  if (!authorized) return Outcome::err(authorized.error());
  return Outcome::ok(JsonRequestParts{url, body.value().jsonBody, body.value().bodyText, authorized.value(),
                                      input.request.http ? input.request.http->encoding : std::nullopt});
}

// The executable POST for prepared parts: JSON content type after the caller's
// headers, and the body. A `gzip` or `zstd` encoding compresses the body and
// sets `content-encoding`; compression failures send plain JSON instead.
executor::HttpRequest jsonPost(const JsonRequestParts &parts);

// The full request preparation: parts, then the executable request.
template <class Request>
lazycode::Result<executor::HttpRequest, schema::AIError> prepareJson(const JsonPartsInput<Request> &input) {
  const auto parts = jsonParts(input);
  if (!parts) return lazycode::Result<executor::HttpRequest, schema::AIError>::err(parts.error());
  return lazycode::Result<executor::HttpRequest, schema::AIError>::ok(jsonPost(parts.value()));
}

// The executor with the request's TLS and timeout applied.
inline executor::Execute execute(const executor::Execute &base,
                                 const std::optional<schema::RequestHttpOptions> &http) {
  return executor::executeWith(base, http);
}

// Sends one request with the request's TLS/timeout applied and `middleware`
// around the send. Upstream's `fetch` override has no port equivalent.
inline asio::awaitable<lazycode::Result<executor::HttpResponse, schema::AIError>> run(
    executor::Execute base, executor::HttpRequest request, std::optional<schema::RequestHttpOptions> http,
    std::optional<executor::HttpMiddleware> middleware = std::nullopt) {
  const executor::Execute sender = execute(base, http);
  co_return co_await sender(std::move(request), middleware.value_or(executor::HttpMiddleware{}),
                            executor::ExecuteOptions{});
}

}  // namespace lazycode::ai::route::send
