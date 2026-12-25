#include "simulation/backend/network.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <utility>

namespace lazycode::simulation::network {
namespace {

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

double wallClock() {
  return static_cast<double>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
          .count());
}

}  // namespace

std::string Url::origin() const {
  std::string out = scheme + "://" + host;
  if (port) out += ":" + std::to_string(*port);
  return out;
}

std::string Url::toString() const {
  std::string out = origin() + path;
  if (!query.empty()) out += "?" + query;
  return out;
}

std::optional<Url> Url::parse(const std::string &input) {
  const auto schemeEnd = input.find("://");
  if (schemeEnd == std::string::npos || schemeEnd == 0) return std::nullopt;
  Url url;
  url.scheme = lower(input.substr(0, schemeEnd));
  std::size_t hostStart = schemeEnd + 3;
  std::size_t hostEnd = input.find_first_of("/?#", hostStart);
  if (hostEnd == std::string::npos) hostEnd = input.size();
  std::string authority = input.substr(hostStart, hostEnd - hostStart);
  if (authority.empty()) return std::nullopt;
  const auto at = authority.rfind('@');
  if (at != std::string::npos) authority = authority.substr(at + 1);
  std::string host = authority;
  if (authority.starts_with("[")) {
    const auto close = authority.find(']');
    if (close == std::string::npos) return std::nullopt;
    host = authority.substr(0, close + 1);
    if (close + 1 < authority.size() && authority[close + 1] == ':') {
      const auto port = authority.substr(close + 2);
      if (!port.empty()) url.port = std::stoi(port);
    }
  } else {
    const auto colon = authority.rfind(':');
    if (colon != std::string::npos) {
      host = authority.substr(0, colon);
      const auto port = authority.substr(colon + 1);
      if (!port.empty()) url.port = std::stoi(port);
    }
  }
  if (host.empty()) return std::nullopt;
  url.host = lower(host);
  if ((url.scheme == "http" && url.port == 80) || (url.scheme == "https" && url.port == 443)) url.port.reset();
  std::size_t cursor = hostEnd;
  if (cursor < input.size() && input[cursor] == '#') {
    cursor = input.size();
  }
  if (cursor < input.size() && input[cursor] != '?') {
    const auto pathEnd = input.find_first_of("?#", cursor);
    url.path = input.substr(cursor, pathEnd == std::string::npos ? std::string::npos : pathEnd - cursor);
    cursor = pathEnd == std::string::npos ? input.size() : pathEnd;
  }
  if (url.path.empty()) url.path = "/";
  if (cursor < input.size() && input[cursor] == '?') {
    const auto queryEnd = input.find('#', cursor);
    url.query = input.substr(cursor + 1, queryEnd == std::string::npos ? std::string::npos : queryEnd - cursor - 1);
  }
  return url;
}

Route json(std::string method, std::string url, Json body) {
  return Route{[method = std::move(method), url = std::move(url), body = std::move(body)](
                   const Request &request, const Url &requestUrl) -> asio::awaitable<MatchResult> {
    if (request.method != method) co_return MatchResult::pass();
    if (requestUrl.origin() + requestUrl.pathname() != url) co_return MatchResult::pass();
    Response response;
    response.status = 200;
    response.headers["content-type"] = "application/json";
    response.body = body.dump();
    co_return MatchResult::ok(std::move(response));
  }};
}

Run::Run(std::vector<Route> routes, Clock clock) : routes_(std::move(routes)), clock_(clock ? std::move(clock) : Clock(wallClock)) {}

asio::awaitable<Result<Response, TransportError>> Run::execute(const Request &request) {
  const std::optional<Url> url = Url::parse(request.url);
  MatchResult matched;
  if (url) {
    for (const auto &route : routes_) {
      matched = co_await route.match(request, *url);
      if (matched.matched) break;
    }
  }
  LogEntry entry;
  entry.time = clock_();
  entry.method = request.method;
  entry.url = url ? url->toString() : request.url;
  entry.matched = matched.matched;
  log_.push_back(std::move(entry));
  if (log_.size() > LOG_LIMIT) {
    log_.erase(log_.begin(), log_.begin() + static_cast<std::ptrdiff_t>(log_.size() - LOG_LIMIT));
  }
  if (matched.matched) {
    if (matched.error) co_return Result<Response, TransportError>::err(std::move(*matched.error));
    co_return Result<Response, TransportError>::ok(std::move(*matched.response));
  }
  co_return Result<Response, TransportError>::err(TransportError{
      "Simulation denied unregistered network destination: " + request.method + " " + (url ? url->toString() : request.url)});
}

}  // namespace lazycode::simulation::network
