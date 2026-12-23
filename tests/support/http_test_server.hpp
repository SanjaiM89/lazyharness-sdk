#pragma once

// Shared helpers for HTTP tests: a one-shot asio test server and a few
// request/response utilities. Everything lives in an anonymous namespace, so
// each test file gets its own copy.

#include <asio.hpp>

#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

inline std::string lowered(std::string text) {
  for (char &character : text) {
    if (character >= 'A' && character <= 'Z') character = static_cast<char>(character - 'A' + 'a');
  }
  return text;
}

inline asio::awaitable<std::string> readRequest(asio::ip::tcp::socket &socket) {
  std::string data;
  char buffer[8192];
  size_t headerEnd = std::string::npos;
  size_t bodyLength = 0;
  while (true) {
    std::error_code error;
    const size_t count = co_await socket.async_read_some(asio::buffer(buffer),
                                                        asio::redirect_error(asio::use_awaitable, error));
    if (error) break;
    data.append(buffer, count);
    if (headerEnd == std::string::npos) {
      headerEnd = data.find("\r\n\r\n");
      if (headerEnd != std::string::npos) {
        const std::string head = lowered(data.substr(0, headerEnd));
        const size_t marker = head.find("content-length:");
        if (marker != std::string::npos) {
          try {
            bodyLength = std::stoul(head.substr(marker + 15));
          } catch (const std::exception &) {
          }
        }
      }
    }
    if (headerEnd != std::string::npos && data.size() >= headerEnd + 4 + bodyLength) break;
  }
  co_return data;
}

using Handler = std::function<asio::awaitable<std::string>(std::string)>;

// One-shot HTTP server: handles `connections` requests, then closes so the
// io_context can drain.
class TestServer {
 public:
  TestServer(asio::io_context &context, Handler handler, int connections = 1)
      : acceptor_(context, asio::ip::tcp::endpoint(asio::ip::make_address("127.0.0.1"), 0)),
        handler_(std::move(handler)) {
    asio::co_spawn(context, loop(connections), asio::detached);
  }

  std::string origin() const {
    return "http://127.0.0.1:" + std::to_string(acceptor_.local_endpoint().port());
  }

  std::string url(const std::string &path = "/") const { return origin() + path; }

 private:
  asio::awaitable<void> loop(int connections) {
    for (int index = 0; index < connections; ++index) {
      std::error_code error;
      auto socket = co_await acceptor_.async_accept(asio::redirect_error(asio::use_awaitable, error));
      if (error) co_return;
      const std::string request = co_await readRequest(socket);
      const std::string response = co_await handler_(request);
      if (!response.empty()) {
        co_await asio::async_write(socket, asio::buffer(response),
                                   asio::redirect_error(asio::use_awaitable, error));
      }
      socket.close();
    }
    std::error_code ignored;
    acceptor_.close(ignored);
  }

  asio::ip::tcp::acceptor acceptor_;
  Handler handler_;
};

inline std::string respond(int status, const std::string &body,
                           const std::map<std::string, std::string> &headers = {}) {
  std::string response = "HTTP/1.1 " + std::to_string(status) + " OK\r\n";
  for (const auto &[name, value] : headers) response += name + ": " + value + "\r\n";
  response += "Content-Length: " + std::to_string(body.size()) + "\r\n";
  response += "Connection: close\r\n\r\n";
  response += body;
  return response;
}

inline asio::awaitable<void> delay(std::chrono::milliseconds duration) {
  asio::steady_timer timer(co_await asio::this_coro::executor, duration);
  std::error_code ignored;
  co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
}

// One-shot HTTP server that writes each response part separately, pausing
// between parts, so a client observes incremental delivery.
class StreamingTestServer {
 public:
  StreamingTestServer(asio::io_context &context, std::vector<std::string> parts,
                      std::chrono::milliseconds gap = std::chrono::milliseconds(0))
      : acceptor_(context, asio::ip::tcp::endpoint(asio::ip::make_address("127.0.0.1"), 0)),
        parts_(std::move(parts)),
        gap_(gap) {
    asio::co_spawn(context, run(), asio::detached);
  }

  std::string origin() const { return "http://127.0.0.1:" + std::to_string(acceptor_.local_endpoint().port()); }

  std::string url(const std::string &path = "/") const { return origin() + path; }

 private:
  asio::awaitable<void> run() {
    std::error_code error;
    auto socket = co_await acceptor_.async_accept(asio::redirect_error(asio::use_awaitable, error));
    if (error) co_return;
    co_await readRequest(socket);
    for (const auto &part : parts_) {
      if (gap_.count() > 0) co_await delay(gap_);
      co_await asio::async_write(socket, asio::buffer(part), asio::redirect_error(asio::use_awaitable, error));
      if (error) co_return;
    }
    socket.close();
  }

  asio::ip::tcp::acceptor acceptor_;
  std::vector<std::string> parts_;
  std::chrono::milliseconds gap_;
};

// use_future needs a default-constructible result type for its exception path.
template <class T>
asio::awaitable<std::optional<T>> asOptional(asio::awaitable<T> inner) {
  co_return std::optional<T>(co_await std::move(inner));
}

// Splits a raw HTTP request into its start line, headers and body.
struct ParsedRequest {
  std::string method;
  std::string target;
  std::map<std::string, std::string> headers;
  std::string body;

  std::optional<std::string> header(const std::string &name) const {
    const auto found = headers.find(lowered(name));
    if (found == headers.end()) return std::nullopt;
    return found->second;
  }
};

inline ParsedRequest parseRequest(const std::string &request) {
  ParsedRequest parsed;
  const size_t headerEnd = request.find("\r\n\r\n");
  if (headerEnd == std::string::npos) return parsed;
  const std::string head = request.substr(0, headerEnd);
  const size_t lineEnd = head.find("\r\n");
  const std::string startLine = head.substr(0, lineEnd);
  const size_t firstSpace = startLine.find(' ');
  const size_t secondSpace = startLine.find(' ', firstSpace + 1);
  parsed.method = startLine.substr(0, firstSpace);
  parsed.target = startLine.substr(firstSpace + 1, secondSpace - firstSpace - 1);
  size_t cursor = lineEnd == std::string::npos ? head.size() : lineEnd + 2;
  while (cursor < head.size()) {
    const size_t end = head.find("\r\n", cursor);
    const std::string line = head.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    cursor = end == std::string::npos ? head.size() : end + 2;
    const size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    const size_t valueStart = line.find_first_not_of(' ', colon + 1);
    const std::string value = valueStart == std::string::npos ? std::string() : line.substr(valueStart);
    parsed.headers.emplace(lowered(line.substr(0, colon)), value);
  }
  parsed.body = request.substr(headerEnd + 4);
  return parsed;
}

}  // namespace
