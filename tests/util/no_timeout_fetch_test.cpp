#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <future>
#include <optional>
#include <stop_token>
#include <string>

#include <asio.hpp>
#include <nlohmann/json.hpp>

#include "platform/http_client.hpp"
#include "support/http_test_server.hpp"
#include "util/no_timeout_fetch.hpp"

using lazycode::platform::HttpClient;
using lazycode::platform::HttpOptions;
using lazycode::platform::HttpRequest;
using lazycode::util::FetchInit;

TEST_CASE("preserves the request init", "[no-timeout-fetch]") {
  asio::io_context context;
  TestServer server(context, [](std::string request) -> asio::awaitable<std::string> {
    const size_t headerEnd = request.find("\r\n\r\n");
    const std::string head = request.substr(0, headerEnd);
    const std::string body = request.substr(headerEnd + 4);
    const std::string method = head.substr(0, head.find(' '));
    std::string header;
    const size_t marker = lowered(head).find("x-test: ");
    if (marker != std::string::npos) {
      header = head.substr(marker + 8, head.find("\r\n", marker) - (marker + 8));
    }
    co_return respond(200, nlohmann::json{{"method", method}, {"header", header}, {"body", body}}.dump());
  });
  HttpClient client(context.get_executor());
  FetchInit init;
  init.method = "POST";
  init.headers = {{"x-test", "value"}};
  init.body = "payload";
  auto future = asio::co_spawn(context, asOptional(lazycode::util::noTimeoutFetch(client, server.url("/echo"), init)),
                              asio::use_future);
  context.run();
  const auto result = *future.get();
  REQUIRE(result.hasValue());
  REQUIRE(nlohmann::json::parse(result->body) ==
          nlohmann::json{{"method", "POST"}, {"header", "value"}, {"body", "payload"}});
}

TEST_CASE("still honours an abort signal", "[no-timeout-fetch]") {
  asio::io_context context;
  TestServer server(context, [](std::string) -> asio::awaitable<std::string> {
    co_await delay(std::chrono::milliseconds(300));
    co_return respond(200, "late");
  });
  HttpClient client(context.get_executor());
  std::stop_source source;
  asio::steady_timer abortTimer(context, std::chrono::milliseconds(50));
  abortTimer.async_wait([&source](std::error_code) { source.request_stop(); });
  FetchInit init;
  init.signal = source.get_token();
  auto future = asio::co_spawn(context, asOptional(lazycode::util::noTimeoutFetch(client, server.url("/hang"), init)),
                              asio::use_future);
  context.run();
  const auto result = *future.get();
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error() == "Aborted");
}

TEST_CASE("returns status headers and body", "[http-client]") {
  asio::io_context context;
  TestServer server(context, [](std::string) -> asio::awaitable<std::string> {
    co_return respond(201, "created", {{"X-Thing", "yes"}});
  });
  HttpClient client(context.get_executor());
  HttpRequest request;
  request.url = server.url("/thing");
  auto future = asio::co_spawn(context, asOptional(client.execute(request)), asio::use_future);
  context.run();
  const auto result = *future.get();
  REQUIRE(result.hasValue());
  REQUIRE(result->status == 201);
  REQUIRE(result->header("X-Thing") == std::optional<std::string>("yes"));
  REQUIRE(result->body == "created");
}

TEST_CASE("decodes chunked responses", "[http-client]") {
  asio::io_context context;
  TestServer server(context, [](std::string) -> asio::awaitable<std::string> {
    co_return std::string("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n") +
            "5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n";
  });
  HttpClient client(context.get_executor());
  HttpRequest request;
  request.url = server.url("/chunked");
  auto future = asio::co_spawn(context, asOptional(client.execute(request)), asio::use_future);
  context.run();
  const auto result = *future.get();
  REQUIRE(result.hasValue());
  REQUIRE(result->body == "hello world");
}

TEST_CASE("times out a slow response", "[http-client]") {
  asio::io_context context;
  TestServer server(context, [](std::string) -> asio::awaitable<std::string> {
    co_await delay(std::chrono::milliseconds(300));
    co_return respond(200, "late");
  });
  HttpClient client(context.get_executor());
  HttpRequest request;
  request.url = server.url("/slow");
  HttpOptions options;
  options.timeout = std::chrono::milliseconds(50);
  auto future = asio::co_spawn(context, asOptional(client.execute(request, options)), asio::use_future);
  context.run();
  const auto result = *future.get();
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error() == "Timed out");
}
