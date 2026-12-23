#pragma once

#include <asio.hpp>

#include <map>
#include <optional>
#include <stop_token>
#include <string>

#include "platform/http_client.hpp"
#include "util/result.hpp"

namespace lazycode::util {

// The subset of fetch's init this port uses.
struct FetchInit {
  std::string method = "GET";
  std::map<std::string, std::string> headers;
  std::optional<std::string> body;
  std::stop_token signal;
};

// Like the platform fetch but with no implicit idle deadline: the request is
// only bounded when a caller passes one, while every other init option
// (including the abort signal) is preserved.
// Arguments are copied into the coroutine frame: awaitables are lazy, so a
// reference to a temporary would dangle before the body starts.
asio::awaitable<Result<platform::HttpResponse, std::string>> noTimeoutFetch(
    platform::HttpClient &client, std::string url, FetchInit init = {});

}  // namespace lazycode::util
