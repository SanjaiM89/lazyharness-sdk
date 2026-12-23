#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "ai/route/executor_service.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::route::executor {

inline constexpr double MAX_SAFE_INTEGER = 9007199254740991.0;
// Longest body excerpt shown when the provider gives no explanation.
inline constexpr std::size_t MAX_BODY_CHARS = 2000;

// A retry hint clamped to a non-negative whole millisecond count. The port's
// retryAfterMs is 32-bit, so values above that clamp too.
uint32_t clampRetryAfterMs(double millis);

// The provider's retry hint: `retry-after-ms`, then `retry-after` seconds or
// an HTTP date resolved against `now`.
std::optional<uint32_t> retryAfterMs(const std::map<std::string, std::string> &headers,
                                    std::chrono::system_clock::time_point now = std::chrono::system_clock::now());

// Rate limit headers in OpenAI (`x-ratelimit-*`) and Anthropic
// (`anthropic-ratelimit-*`) form.
std::optional<schema::HttpRateLimitDetails> rateLimitDetails(const std::map<std::string, std::string> &headers);

// `origin` + `pathname`, or the URL without its query or fragment.
std::string requestTarget(const std::string &url);

// The message for a failed response: the provider's own explanation when the
// body has one, else the HTTP facts, else a capped body excerpt.
std::string providerMessage(const HttpRequest &request, int status, const std::optional<std::string> &body);

struct HttpFailureInput {
  std::string message;
  std::optional<std::string> url;
  std::optional<int> status;
  std::optional<lazycode::schema::Json> data;
  std::optional<std::map<std::string, std::string>> responseHeaders;
  std::optional<std::string> responseBody;
  std::optional<schema::Defect> cause;
};

// The classified failure of a response, with its HTTP diagnostics.
schema::AIError httpFailure(const HttpFailureInput &input);

// The response body stream; its failures are already AI errors.
ByteStream responseStream(const HttpResponse &response);

// The response body as one byte string.
asio::awaitable<lazycode::Result<std::string, schema::AIError>> responseBytes(HttpResponse &response);

// The failure a failed response reports, classified from its status, headers and body.
asio::awaitable<schema::AIError> failedResponse(HttpResponse &response);

// The response when its status is not a failure, else the classified failure.
asio::awaitable<lazycode::Result<HttpResponse, schema::AIError>> statusError(HttpResponse response);

// A provider response that ended without completing.
schema::AIError incompleteStreamError(const std::string &message = "The provider response ended unexpectedly.");

// `execute` presenting `tls` on each request, when set.
Execute withTls(Execute execute, const std::optional<schema::ClientTls> &tls);

// `execute` with `timeout` applied to the request and its response body. An
// invalid timeout fails every call with an InvalidRequest.
Execute withTimeout(Execute execute,
                                 const std::optional<schema::RequestTimeout> &timeout);

// `execute` with a request's `http` TLS and timeout applied.
Execute executeWith(Execute execute,
                                 const std::optional<schema::RequestHttpOptions> &http);

}  // namespace lazycode::ai::route::executor
