#include "ai/route/executor.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <limits>
#include <locale>
#include <regex>
#include <sstream>

#include "ai/provider_error.hpp"
#include "util/js_text.hpp"

namespace lazycode::ai::route::executor {

namespace {

std::string trim(const std::string &value) {
  const std::size_t begin = value.find_first_not_of(" \t\r\n\v\f");
  if (begin == std::string::npos) return "";
  const std::size_t end = value.find_last_not_of(" \t\r\n\v\f");
  return value.substr(begin, end - begin + 1);
}

std::string lowercase(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
  return value;
}

// JavaScript's Number(text) for the forms headers carry, as nullopt when it is NaN.
std::optional<double> jsNumber(const std::string &raw) {
  const std::string text = trim(raw);
  if (text.empty()) return 0.0;
  if (text == "Infinity" || text == "+Infinity") return std::numeric_limits<double>::infinity();
  if (text == "-Infinity") return -std::numeric_limits<double>::infinity();
  if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
    char *end = nullptr;
    const unsigned long long value = std::strtoull(text.c_str() + 2, &end, 16);
    if (end != nullptr && *end == '\0') return static_cast<double>(value);
    return std::nullopt;
  }
  char *end = nullptr;
  const double value = std::strtod(text.c_str(), &end);
  if (end == nullptr || *end != '\0') return std::nullopt;
  return value;
}

// An HTTP date (IMF-fixdate or asctime), as seconds since the epoch.
std::optional<std::time_t> parseHttpDate(const std::string &value) {
  std::tm fields{};
  std::istringstream input(value);
  input.imbue(std::locale::classic());
  input >> std::get_time(&fields, "%a, %d %b %Y %H:%M:%S GMT");
  if (input.fail()) {
    input.clear();
    input.str(value);
    input >> std::get_time(&fields, "%a %b %d %H:%M:%S %Y");
  }
  if (input.fail()) return std::nullopt;
  return timegm(&fields);
}

bool startsWithIgnoreCase(const std::string &value, const std::string &prefix) {
  if (value.size() < prefix.size()) return false;
  return lowercase(value.substr(0, prefix.size())) == prefix;
}

}  // namespace

uint32_t clampRetryAfterMs(double millis) {
  if (!std::isfinite(millis)) return 0;
  const double rounded = std::ceil(millis);
  const double clamped = std::min(MAX_SAFE_INTEGER, std::max(0.0, rounded));
  return static_cast<uint32_t>(std::min<double>(clamped, std::numeric_limits<uint32_t>::max()));
}

std::optional<uint32_t> retryAfterMs(const std::map<std::string, std::string> &headers,
                                    std::chrono::system_clock::time_point now) {
  if (const auto found = headers.find("retry-after-ms"); found != headers.end() && !trim(found->second).empty()) {
    if (const auto millis = jsNumber(found->second); millis.has_value() && std::isfinite(*millis)) {
      return clampRetryAfterMs(*millis);
    }
  }

  const auto found = headers.find("retry-after");
  if (found == headers.end()) return std::nullopt;
  const std::string value = trim(found->second);
  if (value.empty()) return std::nullopt;

  if (const auto seconds = jsNumber(value); seconds.has_value() && std::isfinite(*seconds)) {
    return clampRetryAfterMs(*seconds * 1000);
  }
  if (const auto date = parseHttpDate(value)) {
    const std::time_t nowSeconds = std::chrono::system_clock::to_time_t(now);
    return clampRetryAfterMs(static_cast<double>(*date - nowSeconds) * 1000);
  }
  return std::nullopt;
}

std::optional<schema::HttpRateLimitDetails> rateLimitDetails(const std::map<std::string, std::string> &headers) {
  std::map<std::string, std::string> limit;
  std::map<std::string, std::string> remaining;
  std::map<std::string, std::string> reset;

  static const std::regex openaiLimit("^x-ratelimit-limit-(.+)$");
  static const std::regex openaiRemaining("^x-ratelimit-remaining-(.+)$");
  static const std::regex openaiReset("^x-ratelimit-reset-(.+)$");
  static const std::regex anthropic("^anthropic-ratelimit-(.+)-(limit|remaining|reset)$");

  for (const auto &[name, value] : headers) {
    std::smatch match;
    if (std::regex_match(name, match, openaiLimit)) {
      if (!match[1].str().empty()) limit[match[1]] = value;
      continue;
    }
    if (std::regex_match(name, match, openaiRemaining)) {
      if (!match[1].str().empty()) remaining[match[1]] = value;
      continue;
    }
    if (std::regex_match(name, match, openaiReset)) {
      if (!match[1].str().empty()) reset[match[1]] = value;
      continue;
    }
    if (!std::regex_match(name, match, anthropic)) continue;
    const std::string key = match[1];
    if (key.empty()) continue;
    if (match[2] == "limit") limit[key] = value;
    else if (match[2] == "remaining") remaining[key] = value;
    else reset[key] = value;
  }

  if (limit.empty() && remaining.empty() && reset.empty()) return std::nullopt;
  schema::HttpRateLimitDetails details;
  if (!limit.empty()) details.limit = limit;
  if (!remaining.empty()) details.remaining = remaining;
  if (!reset.empty()) details.reset = reset;
  return details;
}

std::string requestTarget(const std::string &url) {
  const std::size_t scheme = url.find("://");
  if (scheme != std::string::npos) {
    const std::size_t authorityStart = scheme + 3;
    const std::size_t pathStart = url.find_first_of("/?#", authorityStart);
    const std::string origin = url.substr(0, pathStart == std::string::npos ? url.size() : pathStart);
    std::string pathname;
    if (pathStart != std::string::npos && url[pathStart] == '/') {
      const std::size_t end = url.find_first_of("?#", pathStart);
      pathname = url.substr(pathStart, end == std::string::npos ? std::string::npos : end - pathStart);
    }
    // A special-scheme URL always has a path.
    if (pathname.empty()) pathname = "/";
    return origin + pathname;
  }
  return url.substr(0, url.find_first_of("?#"));
}

std::string providerMessage(const HttpRequest &request, int status, const std::optional<std::string> &body) {
  const std::string fallback = "Provider request failed with HTTP " + std::to_string(status);
  const std::string text = body.has_value() ? trim(*body) : "";
  if (const auto message = provider_error::providerErrorMessage(text)) return *message;
  // Gateway and proxy HTML error pages are markup, not an explanation.
  if (text.empty() || startsWithIgnoreCase(text, "<!doctype") || startsWithIgnoreCase(text, "<html")) {
    if (!request.url.empty()) return fallback + " (" + request.method + " " + requestTarget(request.url) + ")";
    return fallback;
  }
  const std::string shown =
      lazycode::util::jsLength(text) > MAX_BODY_CHARS
          ? lazycode::util::jsSlice(text, 0, static_cast<int64_t>(MAX_BODY_CHARS)) + "\xE2\x80\xA6"
          : text;
  return fallback + ": " + shown;
}

schema::AIError httpFailure(const HttpFailureInput &input) {
  const auto headers = input.responseHeaders.value_or(std::map<std::string, std::string>{});
  provider_error::ProviderFailure failure;
  failure.message = input.message;
  failure.status = input.status;
  failure.data = input.data;
  failure.rawBody = input.responseBody;
  failure.retryAfterMs = retryAfterMs(headers);
  failure.rateLimit = rateLimitDetails(headers);
  failure.cause = input.cause;
  if (input.status.has_value() && input.url.has_value()) {
    failure.http = schema::HttpContext{*input.url, *input.status, headers};
  }
  return schema::AIError{provider_error::classifyProviderFailure(failure), std::nullopt};
}

ByteStream responseStream(const HttpResponse &response) { return response.stream; }

asio::awaitable<lazycode::Result<std::string, schema::AIError>> responseBytes(HttpResponse &response) {
  co_return co_await response.text();
}

asio::awaitable<schema::AIError> failedResponse(HttpResponse &response) {
  auto body = co_await response.text();
  const auto text = body ? std::optional<std::string>(body.value()) : std::nullopt;
  HttpFailureInput input;
  input.message = providerMessage(response.request, response.status, text);
  input.url = response.request.url;
  input.status = response.status;
  input.responseHeaders = response.headers;
  input.responseBody = text;
  if (!body) input.cause = schema::Defect{"AIError", body.error().message(), std::nullopt};
  co_return httpFailure(input);
}

asio::awaitable<lazycode::Result<HttpResponse, schema::AIError>> statusError(HttpResponse response) {
  if (response.status < 400) co_return lazycode::Result<HttpResponse, schema::AIError>::ok(std::move(response));
  co_return lazycode::Result<HttpResponse, schema::AIError>::err(co_await failedResponse(response));
}

schema::AIError incompleteStreamError(const std::string &message) {
  schema::Provider reason;
  reason.message = message;
  reason.problem = schema::ProviderProblem::incomplete_stream;
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
}

Execute withTls(Execute execute, const std::optional<schema::ClientTls> &tls) {
  if (!tls.has_value()) return execute;
  return [execute, tls](const HttpRequest &request, const HttpMiddleware &middleware,
                        const ExecuteOptions &options) -> asio::awaitable<lazycode::Result<HttpResponse, schema::AIError>> {
    ExecuteOptions next = options;
    next.tls = tls;
    co_return co_await execute(request, middleware, next);
  };
}

Execute withTimeout(Execute execute, const std::optional<schema::RequestTimeout> &timeout) {
  if (!timeout.has_value()) return execute;
  const auto timeouts = schema::parseTimeouts(timeout);
  if (!timeouts.has_value()) {
    return [](const HttpRequest &, const HttpMiddleware &,
              const ExecuteOptions &) -> asio::awaitable<lazycode::Result<HttpResponse, schema::AIError>> {
      schema::InvalidRequest reason;
      reason.message = "http.timeout is not a valid timeout";
      co_return lazycode::Result<HttpResponse, schema::AIError>::err(schema::AIError{reason, std::nullopt});
    };
  }
  return [execute, parsed = *timeouts](
             const HttpRequest &request, const HttpMiddleware &middleware,
             const ExecuteOptions &options) -> asio::awaitable<lazycode::Result<HttpResponse, schema::AIError>> {
    ExecuteOptions next = options;
    next.timeouts = parsed;
    co_return co_await execute(request, middleware, next);
  };
}

Execute executeWith(Execute execute, const std::optional<schema::RequestHttpOptions> &http) {
  return withTimeout(withTls(std::move(execute), http ? http->tls : std::nullopt),
                     http ? http->timeout : std::nullopt);
}

}  // namespace lazycode::ai::route::executor
