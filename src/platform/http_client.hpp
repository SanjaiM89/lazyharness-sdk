#pragma once

#include <asio.hpp>

#include <chrono>
#include <map>
#include <optional>
#include <stop_token>
#include <string>

#include "util/result.hpp"
#include "util/stream.hpp"

namespace lazycode::platform {

struct HttpRequest {
  std::string method = "GET";
  std::string url;
  std::map<std::string, std::string> headers;
  std::optional<std::string> body;
};

struct HttpResponse {
  int status = 0;
  // Header names are lowercased; repeated headers keep every value.
  std::multimap<std::string, std::string> headers;
  std::string body;

  std::optional<std::string> header(const std::string &name) const;
};

// A response whose headers are available before the body has been read: the
// body stream pulls one decoded chunk per read from the still-open connection
// and closes it at the end (or when the stream is dropped).
struct HttpStreamResponse {
  int status = 0;
  // Header names are lowercased; repeated headers keep every value.
  std::multimap<std::string, std::string> headers;
  lazycode::util::Stream<std::string, std::string> body;

  std::optional<std::string> header(const std::string &name) const;
};

// A PEM client certificate and private key presented on TLS connections.
struct ClientCertificate {
  std::string cert;
  std::string key;
  std::optional<std::string> passphrase;
};

struct HttpOptions {
  // Aborts the request when stop is requested.
  std::stop_token signal;
  // Presented to the server on TLS connections.
  std::optional<ClientCertificate> clientCertificate;
  // Total request deadline; unset means no timeout at all (the platform has
  // no implicit idle deadline).
  std::optional<std::chrono::milliseconds> timeout;
  // Deadline for receiving the response headers, when execution has not
  // already finished. Capped by `timeout`.
  std::optional<std::chrono::milliseconds> headersTimeout;
  // Per-read deadline while consuming the response body, capped by `timeout`.
  std::optional<std::chrono::milliseconds> idleTimeout;
};

// A minimal HTTP/1.1 client: one request per connection, https verified
// against the system trust store. Every request runs to completion on the
// executor it was created with.
class HttpClient {
 public:
  explicit HttpClient(asio::any_io_executor executor) : executor_(std::move(executor)) {}

  // Arguments are copied into the coroutine frame; awaitables are lazy.
  asio::awaitable<Result<HttpResponse, std::string>> execute(HttpRequest request,
                                                             HttpOptions options = {});

  // The streaming form of execute: resolves as soon as the response headers
  // are parsed, with the body read incrementally from the connection. Chunked
  // and length-delimited bodies are decoded, and the deadline and stop token
  // apply to every read, not only to the headers.
  asio::awaitable<Result<HttpStreamResponse, std::string>> executeStreaming(HttpRequest request,
                                                                            HttpOptions options = {});

  const asio::any_io_executor &executor() const { return executor_; }

 private:
  asio::any_io_executor executor_;
};

}  // namespace lazycode::platform
