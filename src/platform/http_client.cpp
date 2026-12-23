#include "platform/http_client.hpp"

#include <openssl/ssl.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <functional>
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

// Loads the client certificate and key into `context`, if any. The passphrase
// callback is installed before the key because OpenSSL asks for it while
// decoding the key.
std::optional<std::string> applyClientCertificate(asio::ssl::context &context,
                                                  const std::optional<ClientCertificate> &certificate) {
  if (!certificate) return std::nullopt;
  if (certificate->passphrase) {
    context.set_password_callback(
        [pass = *certificate->passphrase](std::size_t, asio::ssl::context::password_purpose) { return pass; });
  }
  std::error_code error;
  context.use_certificate(asio::buffer(certificate->cert), asio::ssl::context::pem, error);
  if (error) return "failed to load client certificate: " + error.message();
  context.use_private_key(asio::buffer(certificate->key), asio::ssl::context::pem, error);
  if (error) return "failed to load client private key: " + error.message();
  return std::nullopt;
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

// ---------------------------------------------------------------------------
// Streaming responses
// ---------------------------------------------------------------------------

using Deadline = std::optional<std::chrono::steady_clock::time_point>;

// One raw read from the connection. The concrete stream is held by shared
// ownership so the body stream keeps the connection (and, for TLS, its
// context) alive after the coroutine that opened it returns.
using RawRead = std::function<asio::awaitable<Result<std::size_t, std::string>>(char *, std::size_t)>;

template <class StreamT>
RawRead makeRawRead(std::shared_ptr<StreamT> stream, std::shared_ptr<void> keepAlive = {}) {
  return [stream, keepAlive](char *data, std::size_t size) -> asio::awaitable<Result<std::size_t, std::string>> {
    std::error_code error;
    const std::size_t count = co_await stream->async_read_some(asio::buffer(data, size),
                                                              asio::redirect_error(asio::use_awaitable, error));
    if (error == asio::error::eof) co_return Result<std::size_t, std::string>::ok(0);
    if (error) co_return Result<std::size_t, std::string>::err(error.message());
    co_return Result<std::size_t, std::string>::ok(count);
  };
}

// A raw read that races the connection against the request deadline, an
// optional per-read deadline and the caller's stop token, so a stalled body
// fails like a stalled request.
asio::awaitable<Result<std::size_t, std::string>> readLimited(
    RawRead read, char *data, std::size_t size, Deadline deadline,
    std::optional<std::chrono::milliseconds> idle, std::stop_token signal) {
  using Read = Result<std::size_t, std::string>;
  if (signal.stop_requested()) co_return Read::err("Aborted");
  std::optional<std::chrono::milliseconds> remaining;
  if (deadline) {
    const auto left = *deadline - std::chrono::steady_clock::now();
    remaining = left.count() <= 0
                    ? std::chrono::milliseconds(0)
                    : std::chrono::duration_cast<std::chrono::milliseconds>(left);
  }
  if (idle) remaining = remaining ? std::min(*remaining, *idle) : idle;
  const asio::any_io_executor executor = co_await asio::this_coro::executor;
  auto group = asio::experimental::make_parallel_group(
      asio::co_spawn(executor, asOptional(read(data, size)), asio::deferred),
      asio::co_spawn(executor, waitDeadline(remaining), asio::deferred),
      asio::co_spawn(executor, waitStop(signal), asio::deferred));
  const auto results = co_await group.async_wait(asio::experimental::wait_for_one(), asio::deferred);
  switch (std::get<0>(results)[0]) {
    case 0:
      co_return *std::get<2>(results);
    case 1:
      co_return Read::err("Timed out");
    default:
      co_return Read::err("Aborted");
  }
}

// Decodes one body chunk from buffered bytes. `need` means the buffer cannot
// produce anything yet; `truncated` means the connection ended mid-body.
enum class Pump { chunk, need, done, truncated };

struct BodyState {
  std::string buffer;
  enum class Mode { length, chunked, untilEof } mode = Mode::untilEof;
  std::uint64_t remaining = 0;
  enum class Phase { size, data, dataCrlf, trailer } phase = Phase::size;
  std::uint64_t chunkRemaining = 0;
  bool eof = false;
  bool finished = false;
  Deadline deadline;
  std::optional<std::chrono::milliseconds> idle;
  std::stop_token signal;
};

Pump pump(BodyState &state, std::string &out) {
  switch (state.mode) {
    case BodyState::Mode::length:
      if (state.remaining == 0) return Pump::done;
      if (!state.buffer.empty()) {
        const std::size_t take =
            static_cast<std::size_t>(std::min<std::uint64_t>(state.remaining, state.buffer.size()));
        out = state.buffer.substr(0, take);
        state.buffer.erase(0, take);
        state.remaining -= take;
        return Pump::chunk;
      }
      return state.eof ? Pump::truncated : Pump::need;
    case BodyState::Mode::untilEof:
      if (!state.buffer.empty()) {
        out.swap(state.buffer);
        return Pump::chunk;
      }
      return state.eof ? Pump::done : Pump::need;
    case BodyState::Mode::chunked:
      break;
  }
  while (true) {
    switch (state.phase) {
      case BodyState::Phase::size: {
        const std::size_t lineEnd = state.buffer.find("\r\n");
        if (lineEnd == std::string::npos) return state.eof ? Pump::truncated : Pump::need;
        std::string line = state.buffer.substr(0, lineEnd);
        state.buffer.erase(0, lineEnd + 2);
        if (const std::size_t extension = line.find(';'); extension != std::string::npos) line.resize(extension);
        if (line.empty() || line.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos ||
            line.size() > 16) {
          return Pump::truncated;
        }
        std::uint64_t size = 0;
        try {
          size = std::stoull(line, nullptr, 16);
        } catch (const std::exception &) {
          return Pump::truncated;
        }
        if (size == 0) {
          state.phase = BodyState::Phase::trailer;
        } else {
          state.chunkRemaining = size;
          state.phase = BodyState::Phase::data;
        }
        break;
      }
      case BodyState::Phase::data: {
        if (state.buffer.empty()) return state.eof ? Pump::truncated : Pump::need;
        const std::size_t take = static_cast<std::size_t>(
            std::min<std::uint64_t>(state.chunkRemaining, state.buffer.size()));
        out = state.buffer.substr(0, take);
        state.buffer.erase(0, take);
        state.chunkRemaining -= take;
        if (state.chunkRemaining == 0) state.phase = BodyState::Phase::dataCrlf;
        return Pump::chunk;
      }
      case BodyState::Phase::dataCrlf: {
        if (state.buffer.size() < 2) return state.eof ? Pump::truncated : Pump::need;
        state.buffer.erase(0, 2);
        state.phase = BodyState::Phase::size;
        break;
      }
      case BodyState::Phase::trailer: {
        const std::size_t lineEnd = state.buffer.find("\r\n");
        if (lineEnd == std::string::npos) return state.eof ? Pump::truncated : Pump::need;
        const bool blank = lineEnd == 0;
        state.buffer.erase(0, lineEnd + 2);
        if (blank) return Pump::done;
        break;
      }
    }
  }
}

// The body as a pull stream over the still-open connection.
lazycode::util::Stream<std::string, std::string> makeBodyStream(RawRead read, BodyState initial) {
  using Stream = lazycode::util::Stream<std::string, std::string>;
  using Item = Stream::Item;
  auto state = std::make_shared<BodyState>(std::move(initial));
  return Stream([state, read = std::move(read)]() mutable -> asio::awaitable<Item> {
    const std::shared_ptr<BodyState> st = state;
    const RawRead reader = read;
    char chunk[16384];
    while (true) {
      if (st->finished) co_return Item::ok(std::nullopt);
      std::string out;
      switch (pump(*st, out)) {
        case Pump::chunk:
          co_return Item::ok(std::move(out));
        case Pump::done:
          st->finished = true;
          co_return Item::ok(std::nullopt);
        case Pump::truncated:
          st->finished = true;
          co_return Item::err("unexpected end of HTTP body");
        case Pump::need:
          break;
      }
      auto got = co_await readLimited(reader, chunk, sizeof chunk, st->deadline, st->idle, st->signal);
      if (!got) {
        st->finished = true;
        co_return Item::err(std::move(got).error());
      }
      if (got.value() == 0) {
        st->eof = true;
      } else {
        st->buffer.append(chunk, got.value());
      }
    }
  });
}

struct ResponseHead {
  int status = 0;
  std::multimap<std::string, std::string> headers;
  std::string leftover;

  std::optional<std::string> header(const std::string &name) const {
    const auto found = headers.find(lowered(name));
    if (found == headers.end()) return std::nullopt;
    return found->second;
  }
};

Result<ResponseHead, std::string> parseHead(std::string head, std::string leftover) {
  using Parsed = Result<ResponseHead, std::string>;
  const std::size_t lineEnd = head.find("\r\n");
  if (lineEnd == std::string::npos) return Parsed::err("malformed HTTP response");
  const std::string statusLine = head.substr(0, lineEnd);
  const std::size_t firstSpace = statusLine.find(' ');
  if (firstSpace == std::string::npos) return Parsed::err("malformed HTTP status line");
  int status = 0;
  try {
    status = std::stoi(statusLine.substr(firstSpace + 1));
  } catch (const std::exception &) {
    return Parsed::err("malformed HTTP status line");
  }
  ResponseHead parsed;
  parsed.status = status;
  parsed.leftover = std::move(leftover);
  std::size_t cursor = lineEnd + 2;
  while (cursor < head.size()) {
    const std::size_t end = head.find("\r\n", cursor);
    const std::string line = head.substr(cursor, end == std::string::npos ? std::string::npos : end - cursor);
    cursor = end == std::string::npos ? head.size() : end + 2;
    const std::size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    parsed.headers.emplace(lowered(trimmed(line.substr(0, colon))), trimmed(line.substr(colon + 1)));
  }
  return Parsed::ok(std::move(parsed));
}

// Sends the request and reads up to the end of the response headers, leaving
// the connection open for the body stream.
template <class StreamT>
asio::awaitable<Result<HttpStreamResponse, std::string>> exchangeStreaming(
    std::shared_ptr<StreamT> stream, std::shared_ptr<void> keepAlive, const HttpRequest &request,
    const ParsedUrl &url, Deadline headerDeadline, Deadline bodyDeadline,
    std::optional<std::chrono::milliseconds> idle, std::stop_token signal) {
  using Exchange = Result<HttpStreamResponse, std::string>;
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
  co_await asio::async_write(*stream, asio::buffer(head), asio::redirect_error(asio::use_awaitable, error));
  if (error) co_return Exchange::err(error.message());
  if (request.body) {
    co_await asio::async_write(*stream, asio::buffer(*request.body),
                              asio::redirect_error(asio::use_awaitable, error));
    if (error) co_return Exchange::err(error.message());
  }

  const RawRead read = makeRawRead(stream, keepAlive);
  std::string buffer;
  std::size_t headersEnd = std::string::npos;
  char chunk[16384];
  while ((headersEnd = buffer.find("\r\n\r\n")) == std::string::npos) {
    auto got = co_await readLimited(read, chunk, sizeof chunk, headerDeadline, std::nullopt, signal);
    if (!got) co_return Exchange::err(std::move(got).error());
    if (got.value() == 0) co_return Exchange::err("connection closed before the response headers");
    buffer.append(chunk, got.value());
  }

  auto parsed = parseHead(buffer.substr(0, headersEnd), buffer.substr(headersEnd + 4));
  if (!parsed) co_return Exchange::err(std::move(parsed).error());
  ResponseHead response = std::move(parsed).value();

  BodyState state;
  state.deadline = bodyDeadline;
  state.idle = idle;
  state.signal = signal;
  state.buffer = std::move(response.leftover);
  const auto transfer = response.header("transfer-encoding");
  const auto length = response.header("content-length");
  const bool noBody = request.method == "HEAD" || response.status == 204 || response.status == 304;
  if (noBody) {
    state.mode = BodyState::Mode::length;
    state.remaining = 0;
  } else if (transfer && lowered(*transfer).find("chunked") != std::string::npos) {
    state.mode = BodyState::Mode::chunked;
  } else if (length) {
    state.mode = BodyState::Mode::length;
    try {
      state.remaining = std::stoull(*length);
    } catch (const std::exception &) {
      state.mode = BodyState::Mode::untilEof;
    }
  } else {
    state.mode = BodyState::Mode::untilEof;
  }

  HttpStreamResponse result;
  result.status = response.status;
  result.headers = std::move(response.headers);
  result.body = makeBodyStream(read, std::move(state));
  co_return Exchange::ok(std::move(result));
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
  auto perform = [](HttpClient *client, HttpRequest request,
                    std::optional<ClientCertificate> certificate) -> asio::awaitable<Execute> {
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
    if (const auto certificateError = applyClientCertificate(context, certificate)) {
      co_return Execute::err(*certificateError);
    }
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
      asio::co_spawn(executor, asOptional(perform(this, request, options.clientCertificate)),
                     asio::deferred),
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

std::optional<std::string> HttpStreamResponse::header(const std::string &name) const {
  const auto found = headers.find(lowered(name));
  if (found == headers.end()) return std::nullopt;
  return found->second;
}

asio::awaitable<Result<HttpStreamResponse, std::string>> HttpClient::executeStreaming(
    HttpRequest request, HttpOptions options) {
  using Execute = Result<HttpStreamResponse, std::string>;
  const auto started = std::chrono::steady_clock::now();
  Deadline deadline;
  if (options.timeout) deadline = started + *options.timeout;
  Deadline headerDeadline = deadline;
  if (options.headersTimeout) {
    const auto headers = started + *options.headersTimeout;
    headerDeadline = deadline ? Deadline(std::min(*deadline, headers)) : Deadline(headers);
  }
  const std::optional<std::chrono::milliseconds> idle = options.idleTimeout;
  const std::stop_token signal = options.signal;

  auto perform = [](HttpClient *client, HttpRequest request, Deadline headerDeadline,
                    Deadline bodyDeadline, std::optional<std::chrono::milliseconds> idle,
                    std::optional<ClientCertificate> certificate,
                    std::stop_token signal) -> asio::awaitable<Execute> {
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

    if (!url->tls) {
      auto stream = std::make_shared<asio::ip::tcp::socket>(std::move(socket));
      co_return co_await exchangeStreaming(stream, {}, request, *url, headerDeadline, bodyDeadline, idle,
                                          signal);
    }

    // The TLS context must outlive the connection, which the body stream keeps
    // open after this coroutine returns.
    auto context = std::make_shared<asio::ssl::context>(asio::ssl::context::tls_client);
    context->set_default_verify_paths(error);
    if (const auto certificateError = applyClientCertificate(*context, certificate)) {
      co_return Execute::err(*certificateError);
    }
    auto stream = std::make_shared<asio::ssl::stream<asio::ip::tcp::socket>>(std::move(socket), *context);
    if (SSL_set_tlsext_host_name(stream->native_handle(), url->host.c_str()) != 1) {
      co_return Execute::err("failed to set TLS server name");
    }
    stream->set_verify_mode(asio::ssl::verify_peer);
    stream->set_verify_callback(asio::ssl::host_name_verification(url->host));
    co_await stream->async_handshake(asio::ssl::stream_base::client,
                                     asio::redirect_error(asio::use_awaitable, error));
    if (error) co_return Execute::err(error.message());
    co_return co_await exchangeStreaming(stream, std::shared_ptr<void>(context), request, *url,
                                        headerDeadline, bodyDeadline, idle, signal);
  };

  const asio::any_io_executor executor = co_await asio::this_coro::executor;
  auto group = asio::experimental::make_parallel_group(
      asio::co_spawn(executor,
                     asOptional(perform(this, request, headerDeadline, deadline, idle,
                                        options.clientCertificate, signal)),
                     asio::deferred),
      asio::co_spawn(executor, waitDeadline(options.timeout), asio::deferred),
      asio::co_spawn(executor, waitStop(signal), asio::deferred));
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
