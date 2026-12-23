#include "ai/route/executor_http.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace lazycode::ai::route::executor {
namespace {

using Clock = std::chrono::steady_clock;

uint32_t toMillis(std::chrono::milliseconds value) {
  const auto count = value.count();
  if (count <= 0) return 0;
  constexpr auto max = std::numeric_limits<uint32_t>::max();
  return static_cast<uint32_t>(std::min<std::int64_t>(count, max));
}

// The executor's timeouts: the options' when set, else the defaults.
schema::Timeouts effectiveTimeouts(const std::optional<schema::Timeouts> &given) {
  if (given) return *given;
  if (const auto defaults = schema::parseTimeouts(std::nullopt)) return *defaults;
  return {};
}

schema::AIError networkFailure(const std::string &message, const HttpRequest &request,
                               schema::TransportOperation operation,
                               std::optional<schema::HttpContext> http = std::nullopt) {
  schema::Network reason;
  reason.message = message;
  reason.operation = operation;
  reason.url = request.url;
  reason.http = std::move(http);
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
}

schema::AIError timeoutFailure(const std::string &message, const HttpRequest &request,
                               schema::TimeoutScope scope, std::optional<uint32_t> timeoutMs,
                               std::optional<schema::HttpContext> http = std::nullopt) {
  schema::Timeout reason;
  reason.message = message;
  reason.scope = scope;
  reason.timeoutMs = timeoutMs;
  reason.operation = schema::TransportOperation::request;
  reason.url = request.url;
  reason.http = std::move(http);
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
}

// A failed send before the response exists. A timed-out send is scoped by the
// limit that elapsed: the whole request when it is shorter than the header
// limit, else the header limit itself.
schema::AIError classifySendFailure(const std::string &message, const HttpRequest &request,
                                   const schema::Timeouts &timeouts) {
  if (message != "Timed out") {
    return networkFailure(message, request, schema::TransportOperation::request);
  }
  const bool total = timeouts.total && timeouts.headers && *timeouts.total < *timeouts.headers;
  const auto limit = total ? timeouts.total : timeouts.headers;
  return timeoutFailure("Timed out waiting for response headers", request,
                        total ? schema::TimeoutScope::total : schema::TimeoutScope::headers,
                        limit ? std::optional<uint32_t>(toMillis(*limit)) : std::nullopt);
}

// Multimap to record: repeated headers keep every value, comma-joined.
std::map<std::string, std::string> headerRecord(const std::multimap<std::string, std::string> &headers) {
  std::map<std::string, std::string> record;
  for (const auto &[name, value] : headers) {
    const auto [found, inserted] = record.emplace(name, value);
    if (!inserted) found->second += ", " + value;
  }
  return record;
}

platform::ClientCertificate certificateOf(const schema::ClientTls &tls) {
  return platform::ClientCertificate{tls.cert, tls.key, tls.passphrase};
}

// The response body, mapping transport failures to classified AI errors.
ByteStream byteStream(util::Stream<std::string, std::string> source, HttpRequest request, int status,
                      std::map<std::string, std::string> headers, schema::Timeouts timeouts,
                      Clock::time_point started) {
  using Item = ByteStream::Item;
  return ByteStream([source = std::move(source), request = std::move(request), status,
                     headers = std::move(headers), timeouts,
                     started]() mutable -> asio::awaitable<Item> {
    auto item = co_await source.next();
    if (!item) {
      const std::string message = std::move(item).error();
      schema::HttpContext http{request.url, status, headers};
      if (message == "Timed out") {
        const bool total = timeouts.total && Clock::now() - started >= *timeouts.total;
        co_return Item::err(timeoutFailure(
            "Timed out waiting for response data", request,
            total ? schema::TimeoutScope::total : schema::TimeoutScope::chunk,
            toMillis(total ? *timeouts.total : timeouts.chunk.value_or(std::chrono::milliseconds(0))),
            std::move(http)));
      }
      co_return Item::err(
          networkFailure(message, request, schema::TransportOperation::read, std::move(http)));
    }
    if (!item->has_value()) co_return Item::ok(std::nullopt);
    co_return Item::ok(std::move(**item));
  });
}

}  // namespace

Execute httpExecute(platform::HttpClient client) {
  return [client](const HttpRequest &request, const HttpMiddleware &middleware,
                  const ExecuteOptions &options) -> asio::awaitable<Result<HttpResponse, schema::AIError>> {
    using Outcome = Result<HttpResponse, schema::AIError>;
    const schema::Timeouts timeouts = effectiveTimeouts(options.timeouts);
    const Clock::time_point started = Clock::now();
    const std::optional<platform::ClientCertificate> certificate =
        options.tls ? std::optional<platform::ClientCertificate>(certificateOf(*options.tls)) : std::nullopt;

    const HttpHandler base = [client, timeouts, started, certificate](
                                 const HttpRequest &input) -> asio::awaitable<HandlerResult> {
      platform::HttpRequest wire;
      wire.method = input.method;
      wire.url = input.url;
      wire.headers = input.headers;
      wire.body = input.body;
      platform::HttpOptions httpOptions;
      httpOptions.headersTimeout = timeouts.headers;
      httpOptions.timeout = timeouts.total;
      httpOptions.idleTimeout = timeouts.chunk;
      httpOptions.clientCertificate = certificate;
      platform::HttpClient sender = client;
      auto raw = co_await sender.executeStreaming(std::move(wire), httpOptions);
      if (!raw) co_return HandlerResult::err(std::move(raw).error());
      HttpResponse response;
      response.request = input;
      response.status = raw->status;
      response.headers = headerRecord(raw->headers);
      response.stream = byteStream(std::move(raw->body), input, response.status, response.headers,
                                   timeouts, started);
      co_return HandlerResult::ok(std::move(response));
    };

    HttpHandler handler = base;
    if (middleware) {
      handler = [middleware, base](const HttpRequest &input) -> asio::awaitable<HandlerResult> {
        co_return co_await middleware(input, base);
      };
    }

    auto response = co_await handler(request);
    if (!response) {
      co_return Outcome::err(classifySendFailure(std::move(response).error(), request, timeouts));
    }
    co_return co_await statusError(std::move(response).value());
  };
}

}  // namespace lazycode::ai::route::executor
