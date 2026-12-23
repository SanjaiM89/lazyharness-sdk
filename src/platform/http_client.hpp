#pragma once

#include <asio.hpp>

#include <chrono>
#include <map>
#include <optional>
#include <stop_token>
#include <string>

#include "util/result.hpp"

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

struct HttpOptions {
  // Aborts the request when stop is requested.
  std::stop_token signal;
  // Total request deadline; unset means no timeout at all (the platform has
  // no implicit idle deadline).
  std::optional<std::chrono::milliseconds> timeout;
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

  const asio::any_io_executor &executor() const { return executor_; }

 private:
  asio::any_io_executor executor_;
};

}  // namespace lazycode::platform
