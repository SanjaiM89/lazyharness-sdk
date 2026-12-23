#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <future>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#include <asio.hpp>

#include "platform/http_client.hpp"
#include "support/http_test_server.hpp"

using lazycode::platform::HttpClient;
using lazycode::platform::HttpOptions;
using lazycode::platform::HttpRequest;

namespace {

struct Streamed {
  int status = 0;
  std::optional<std::string> header;
  std::vector<std::string> chunks;
  std::optional<std::string> error;
};

// Runs one streaming request to completion, recording the headers and every
// body chunk (or the first failure).
asio::awaitable<std::optional<Streamed>> readStreaming(HttpClient &client, HttpRequest request,
                                                      HttpOptions options = {}) {
  Streamed out;
  auto response = co_await client.executeStreaming(request, options);
  if (!response) {
    out.error = std::move(response).error();
    co_return out;
  }
  out.status = response->status;
  out.header = response->header("x-thing");
  while (true) {
    auto item = co_await response->body.next();
    if (!item) {
      out.error = std::move(item).error();
      break;
    }
    if (!item->has_value()) break;
    out.chunks.push_back(std::move(**item));
  }
  co_return out;
}

std::string joined(const std::vector<std::string> &chunks) {
  std::string out;
  for (const auto &chunk : chunks) out += chunk;
  return out;
}

}  // namespace

TEST_CASE("streams headers before the body arrives", "[http-client]") {
  asio::io_context context;
  StreamingTestServer server(context,
                             {"HTTP/1.1 200 OK\r\nContent-Length: 10\r\nX-Thing: yes\r\n\r\n", "hello", "world"},
                             std::chrono::milliseconds(100));
  HttpClient client(context.get_executor());
  HttpRequest request;
  request.url = server.url("/stream");
  auto future = asio::co_spawn(context, readStreaming(client, request), asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(result->error == std::nullopt);
  REQUIRE(result->status == 200);
  REQUIRE(result->header == std::optional<std::string>("yes"));
  REQUIRE(joined(result->chunks) == "helloworld");
  // Each server write was a separate read: the body really was incremental.
  REQUIRE(result->chunks.size() == 2);
}

TEST_CASE("decodes chunked bodies across reads", "[http-client]") {
  asio::io_context context;
  StreamingTestServer server(
      context,
      {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n", "5\r\nhel", "lo\r\n6\r\n world\r\n0\r\n\r\n"},
      std::chrono::milliseconds(50));
  HttpClient client(context.get_executor());
  HttpRequest request;
  request.url = server.url("/chunked");
  auto future = asio::co_spawn(context, readStreaming(client, request), asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(result->error == std::nullopt);
  REQUIRE(joined(result->chunks) == "hello world");
}

TEST_CASE("delivers body bytes that arrived with the headers", "[http-client]") {
  asio::io_context context;
  StreamingTestServer server(context, {"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello"});
  HttpClient client(context.get_executor());
  HttpRequest request;
  request.url = server.url("/together");
  auto future = asio::co_spawn(context, readStreaming(client, request), asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(result->error == std::nullopt);
  REQUIRE(joined(result->chunks) == "hello");
}

TEST_CASE("fails a body that ends before its content length", "[http-client]") {
  asio::io_context context;
  StreamingTestServer server(context, {"HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nshort"});
  HttpClient client(context.get_executor());
  HttpRequest request;
  request.url = server.url("/short");
  auto future = asio::co_spawn(context, readStreaming(client, request), asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(result->error == std::optional<std::string>("unexpected end of HTTP body"));
}

TEST_CASE("honours a stop signal while reading the body", "[http-client]") {
  asio::io_context context;
  StreamingTestServer server(context,
                             {"HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\n", "late"},
                             std::chrono::milliseconds(300));
  HttpClient client(context.get_executor());
  std::stop_source source;
  asio::steady_timer abortTimer(context, std::chrono::milliseconds(50));
  abortTimer.async_wait([&source](std::error_code) { source.request_stop(); });
  HttpRequest request;
  request.url = server.url("/abort");
  HttpOptions options;
  options.signal = source.get_token();
  auto future = asio::co_spawn(context, readStreaming(client, request, options), asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(result->error == std::optional<std::string>("Aborted"));
}

TEST_CASE("times out while reading the body", "[http-client]") {
  asio::io_context context;
  StreamingTestServer server(context,
                             {"HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\n", "late"},
                             std::chrono::milliseconds(300));
  HttpClient client(context.get_executor());
  HttpRequest request;
  request.url = server.url("/timeout");
  HttpOptions options;
  options.timeout = std::chrono::milliseconds(50);
  auto future = asio::co_spawn(context, readStreaming(client, request, options), asio::use_future);
  context.run();
  const auto result = future.get();
  REQUIRE(result.has_value());
  REQUIRE(result->error == std::optional<std::string>("Timed out"));
}
