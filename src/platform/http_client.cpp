#include "platform/http_client.hpp"

#include <openssl/ssl.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <asio/experimental/cancellation_condition.hpp>
#include <asio/experimental/parallel_group.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/ssl.hpp>

namespace lazycode::platform {
namespace {

struct ParsedUrl {
  bool tls = false;
  std::string host;
  std::string port;
  std::string target;
  std::string authority;
};

std::string lowered(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return text;
}

std::string trimmed(std::string_view text) {
  const size_t begin = text.find_first_not_of(" \t\r\n");
  if (begin == std::string_view::npos) return {};
  const size_t end = text.find_last_not_of(" \t\r\n");
  return std::string(text.substr(begin, end - begin + 1));
}

std::optional<ParsedUrl> parseUrl(const std::string &url) {
  const size_t schemeEnd = url.find("://");
  if (schemeEnd == std::string::npos) return std::nullopt;
  const std::string scheme = lowered(url.substr(0, schemeEnd));
  if (scheme != "http" && scheme != "https") return std::nullopt;

  const size_t authorityStart = schemeEnd + 3;
  const size_t pathStart = url.find_first_of("/?#", authorityStart);
  std::string authority =
      url.substr(authorityStart, pathStart == std::string::npos ? std::string::npos : pathStart - authorityStart);
  if (const size_t at = authority.rfind('@'); at != std::string::npos) authority = authority.substr(at + 1);
  if (authority.empty()) return std::nullopt;

  std::string target = pathStart == std::string::npos ? "/" : url.substr(pathStart);
  if (!target.empty() && (target.front() == '?' || target.front() == '#')) target.insert(target.begin(), '/');
  if (const size_t fragment = target.find('#'); fragment != std::string::npos) target.resize(fragment);

  std::string host = authority;
  std::string port;
  if (authority.front() == '[') {
    const size_t close = authority.find(']');
    if (close == std::string::npos) return std::nullopt;
    host = authority.substr(1, close - 1);
    if (close + 1 < authority.size() && authority[close + 1] == ':') port = authority.substr(close + 2);
  } else if (const size_t colon = authority.rfind(':'); colon != std::string::npos) {
    host = authority.substr(0, colon);
    port = authority.substr(colon + 1);
  }
  if (host.empty()) return std::nullopt;
  if (port.empty()) port = scheme == "https" ? "443" : "80";
  return ParsedUrl{scheme == "https", host, port, target, authority};
}

std::optional<std::string> decodeChunked(std::string_view input) {
  std::string out;
  size_t cursor = 0;
  while (true) {
    const size_t lineEnd = input.find("\r\n", cursor);
    if (lineEnd == std::string_view::npos) return std::nullopt;
    size_t size = 0;
    try {
      size = std::stoul(std::string(input.substr(cursor, lineEnd - cursor)), nullptr, 16);
    } catch (const std::exception &) {
      return std::nullopt;
    }
    cursor = lineEnd + 2;
    if (size == 0) return out;
    if (cursor + size > input.size()) return std::nullopt;
    out.append(input.substr(cursor, size));
    cursor += size + 2;
  }
}

Result<HttpResponse, std::string> parseResponse(std::string raw) {
  using Parsed = Result<HttpResponse, std::string>;
  const size_t lineEnd = raw.find("\r\n");
  if (lineEnd == std::string::npos) return Parsed::err("malformed HTTP response");
  const std::string statusLine = raw.substr(0, lineEnd);
  const size_t firstSpace = statusLine.find(' ');
  if (firstSpace == std::string::npos) return Parsed::err("malformed HTTP status line");
  int status = 0;
  try {
    status = std::stoi(statusLine.substr(firstSpace + 1));
  } catch (const std::exception &) {
    return Parsed::err("malformed HTTP status line");
  }
  const size_t headersEnd = raw.find("\r\n\r\n", lineEnd + 2);
  if (headersEnd == std::string::npos) return Parsed::err("malformed HTTP response headers");

  HttpResponse response;
  response.status = status;
  size_t cursor = lineEnd + 2;
  while (cursor < headersEnd) {
    const size_t end = raw.find("\r\n", cursor);
    if (end == std::string::npos || end > headersEnd) break;
    const std::string line = raw.substr(cursor, end - cursor);
    cursor = end + 2;
    const size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    response.headers.emplace(lowered(trimmed(line.substr(0, colon))), trimmed(line.substr(colon + 1)));
  }

  std::string body = raw.substr(headersEnd + 4);
  const auto encoding = response.header("transfer-encoding");
  const auto length = response.header("content-length");
  if (encoding && lowered(*encoding).find("chunked") != std::string::npos) {
    auto decoded = decodeChunked(body);
    if (!decoded) return Parsed::err("malformed chunked HTTP body");
    body = std::move(*decoded);
  } else if (length) {
    try {
      const size_t expected = std::stoull(*length);
      if (body.size() > expected) body.resize(expected);
    } catch (const std::exception &) {
    }
  }
  response.body = std::move(body);
  return Parsed::ok(std::move(response));
}

// Reads the whole connection into `raw`; the server closes it after the
// response because every request asks for `Connection: close`.
template <class Stream>
asio::awaitable<Result<void, std::string>> readAll(Stream &stream, std::string &raw) {
  using Read = Result<void, std::string>;
  char chunk[16384];
  while (true) {
    std::error_code error;
    const size_t count = co_await stream.async_read_some(asio::buffer(chunk),
                                                        asio::redirect_error(asio::use_awaitable, error));
    if (error == asio::error::eof) co_return Read::ok();
    if (error) co_return Read::err(error.message());
    raw.append(chunk, count);
  }
}

template <class Stream>
asio::awaitable<Result<HttpResponse, std::string>> exchange(Stream &stream, const HttpRequest &request,
                                                            const ParsedUrl &url) {
  using Exchange = Result<HttpResponse, std::string>;
  std::string head = request.method + " " + url.target + " HTTP/1.1\r\n";
  bool hasHost = false;
  bool hasConnection = false;
  bool hasLength = false;
  for (const auto &[name, value] : request.headers) {
    const std::string lower = lowered(name);
    hasHost = hasHost || lower == "host";
    hasConnection = hasConnection || lower == "connection";
    hasLength = hasLength || lower == "content-length";
    head += name + ": " + value + "\r\n";
  }
  if (!hasHost) head += "Host: " + url.authority + "\r\n";
  if (!hasConnection) head += "Connection: close\r\n";
  if (request.body && !hasLength) head += "Content-Length: " + std::to_string(request.body->size()) + "\r\n";
  head += "\r\n";

  std::error_code error;
  co_await asio::async_write(stream, asio::buffer(head), asio::redirect_error(asio::use_awaitable, error));
  if (error) co_return Exchange::err(error.message());
  if (request.body) {
    co_await asio::async_write(stream, asio::buffer(*request.body),
                              asio::redirect_error(asio::use_awaitable, error));
    if (error) co_return Exchange::err(error.message());
  }

  std::string raw;
  auto read = co_await readAll(stream, raw);
  if (!read) co_return Exchange::err(read.error());
  co_return parseResponse(std::move(raw));
}

// co_spawn's completion signature needs a default-constructible result type
// for its exception path; optional provides one.
template <class T>
asio::awaitable<std::optional<T>> asOptional(asio::awaitable<T> inner) {
  co_return std::optional<T>(co_await std::move(inner));
}

asio::awaitable<size_t> waitDeadline(std::optional<std::chrono::milliseconds> timeout) {
  asio::steady_timer timer(co_await asio::this_coro::executor);
  if (timeout) {
    timer.expires_after(*timeout);
  } else {
    timer.expires_at(std::chrono::steady_clock::time_point::max());
  }
  std::error_code ignored;
  co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
  co_return size_t(0);
}

asio::awaitable<size_t> waitStop(std::stop_token signal) {
  const asio::any_io_executor executor = co_await asio::this_coro::executor;
  if (signal.stop_requested()) co_return size_t(0);
  struct State {
    explicit State(asio::any_io_executor executor) : timer(std::move(executor)) {}
    asio::steady_timer timer;
  };
  auto state = std::make_shared<State>(executor);
  state->timer.expires_at(std::chrono::steady_clock::time_point::max());
  std::stop_callback callback(signal, [state, executor] {
    asio::post(executor, [state] { state->timer.cancel(); });
  });
  std::error_code ignored;
  co_await state->timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
  co_return size_t(0);
}

}  // namespace

std::optional<std::string> HttpResponse::header(const std::string &name) const {
  const auto found = headers.find(lowered(name));
  if (found == headers.end()) return std::nullopt;
  return found->second;
}

asio::awaitable<Result<HttpResponse, std::string>> HttpClient::execute(HttpRequest request,
                                                                       HttpOptions options) {
  using Execute = Result<HttpResponse, std::string>;
  // The request coroutine is cancelled through the awaitable cancellation
  // state when the deadline or stop token wins, which aborts its socket ops.
  auto perform = [](HttpClient *client, HttpRequest request) -> asio::awaitable<Execute> {
    const auto url = parseUrl(request.url);
    if (!url) co_return Execute::err("invalid URL: " + request.url);

    asio::ip::tcp::resolver resolver(client->executor_);
    std::error_code error;
    const auto endpoints = co_await resolver.async_resolve(url->host, url->port,
                                                           asio::redirect_error(asio::use_awaitable, error));
    if (error) co_return Execute::err(error.message());
    asio::ip::tcp::socket socket(client->executor_);
    co_await asio::async_connect(socket, endpoints, asio::redirect_error(asio::use_awaitable, error));
    if (error) co_return Execute::err(error.message());

    if (!url->tls) co_return co_await exchange(socket, request, *url);

    asio::ssl::context context(asio::ssl::context::tls_client);
    context.set_default_verify_paths(error);
    asio::ssl::stream<asio::ip::tcp::socket> stream(std::move(socket), context);
    if (SSL_set_tlsext_host_name(stream.native_handle(), url->host.c_str()) != 1) {
      co_return Execute::err("failed to set TLS server name");
    }
    stream.set_verify_mode(asio::ssl::verify_peer);
    stream.set_verify_callback(asio::ssl::host_name_verification(url->host));
    co_await stream.async_handshake(asio::ssl::stream_base::client,
                                   asio::redirect_error(asio::use_awaitable, error));
    if (error) co_return Execute::err(error.message());
    co_return co_await exchange(stream, request, *url);
  };

  const asio::any_io_executor executor = co_await asio::this_coro::executor;
  auto group = asio::experimental::make_parallel_group(
      asio::co_spawn(executor, asOptional(perform(this, request)), asio::deferred),
      asio::co_spawn(executor, waitDeadline(options.timeout), asio::deferred),
      asio::co_spawn(executor, waitStop(options.signal), asio::deferred));
  const auto results = co_await group.async_wait(asio::experimental::wait_for_one(), asio::deferred);
  switch (std::get<0>(results)[0]) {
    case 0:
      co_return *std::get<2>(results);
    case 1:
      co_return Execute::err("Timed out");
    default:
      co_return Execute::err("Aborted");
  }
}

}  // namespace lazycode::platform
