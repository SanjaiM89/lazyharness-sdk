#pragma once

#include <asio.hpp>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "ai/schema/errors.hpp"
#include "ai/schema/options.hpp"
#include "util/result.hpp"
#include "util/stream.hpp"

// The request executor: one HTTP send with optional middleware. The service
// tag lives in this leaf module so media assets can require the executor
// without the full executor implementation.
namespace lazycode::ai::route::executor {

// Raw response bytes.
using ByteStream = lazycode::util::Stream<std::string, schema::AIError>;

struct HttpRequest {
  std::string method = "GET";
  std::string url;
  std::map<std::string, std::string> headers;
  std::optional<std::string> body;

  bool operator==(const HttpRequest &) const = default;
};

struct HttpResponse {
  HttpRequest request;
  int status = 0;
  std::map<std::string, std::string> headers;
  ByteStream stream;

  // Reads the whole body as text.
  asio::awaitable<lazycode::Result<std::string, schema::AIError>> text();
};

// What one HTTP operation is: sending, or reading the response.
enum class HttpOperation { request, read };

// The raw transport failure a handler or middleware sees, before the
// executor classifies it.
using TransportError = std::string;
using HandlerResult = lazycode::Result<HttpResponse, TransportError>;
using HttpHandler = std::function<asio::awaitable<HandlerResult>(const HttpRequest &)>;
using HttpMiddleware =
    std::function<asio::awaitable<HandlerResult>(const HttpRequest &, const HttpHandler &)>;

// Per-request executor context: the client certificate to present and the
// per-phase time limits. Upstream provides these as Effect services.
struct ExecuteOptions {
  std::optional<schema::ClientTls> tls;
  std::optional<schema::Timeouts> timeouts;

  bool operator==(const ExecuteOptions &) const = default;
};

using Execute = std::function<asio::awaitable<lazycode::Result<HttpResponse, schema::AIError>>(
    const HttpRequest &, const HttpMiddleware &, const ExecuteOptions &)>;

struct Interface {
  Execute execute;
};

// `outer` wraps `inner`: it sees the request first and the response last.
std::optional<HttpMiddleware> composeMiddleware(const std::optional<HttpMiddleware> &outer,
                                                const std::optional<HttpMiddleware> &inner);

// Response headers as a plain record.
std::map<std::string, std::string> headerDetails(const std::map<std::string, std::string> &headers);

schema::HttpContext responseHttp(const HttpResponse &response);

}  // namespace lazycode::ai::route::executor
