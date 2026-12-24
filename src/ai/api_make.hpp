#pragma once

#include <functional>
#include <optional>
#include <string>

#include "ai/api.hpp"
#include "ai/route/client.hpp"
#include "ai/route/executor_service.hpp"
#include "ai/schema/errors.hpp"
#include "util/result.hpp"

// `Api.make`: a language API from one function. The request the function gets
// is normalized: tool namespaces flattened and chronological system messages
// sent as `<system-update>` user text in place. Its HTTP goes through the
// request's TLS, timeouts and the caller's middleware.
namespace lazycode::ai::api_make {

using Request = route::Request;
using HttpResponse = route::executor::HttpResponse;
using HttpRequest = route::executor::HttpRequest;

// What the stream function is given besides the request: the resolved API key
// and how to send HTTP through the client.
struct Context {
  // The request's own key, else the provider's key or environment variable.
  // Unset when no key is configured or the provider uses non-key auth.
  std::optional<std::string> apiKey;
  // Sends one HTTP request with the request's TLS/timeouts and the caller's
  // middleware applied; a failed status is the classified AIError.
  std::function<asio::awaitable<lazycode::Result<HttpResponse, schema::AIError>>(const HttpRequest &)> send;
};

// Turns a normalized request into events; the client requires a terminal
// `finish` event.
using StreamFunction = std::function<route::client::EventStream(const Request &, const Context &)>;

// A language API from one function, served by a provider like a built-in one.
api::LanguageApi make(std::string name, StreamFunction stream);

}  // namespace lazycode::ai::api_make
