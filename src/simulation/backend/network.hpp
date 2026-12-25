#pragma once

#include <asio.hpp>

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "protocol/simulation.hpp"
#include "util/result.hpp"

namespace lazycode::simulation::network {

using Json = schema::Json;
using LogEntry = protocol::simulation::backend::NetworkLogEntry;

// The subset of a WHATWG URL the route table needs: origin matching and the
// string form recorded in the request log.
struct Url {
  std::string scheme;
  std::string host;
  std::optional<int> port;  // only when non-default
  std::string path = "/";
  std::string query;

  std::string origin() const;
  std::string pathname() const { return path; }
  std::string toString() const;

  static std::optional<Url> parse(const std::string &input);
};

struct Request {
  std::string method = "GET";
  std::string url;
  std::map<std::string, std::string> headers;
  std::optional<std::string> body;
};

struct Response {
  int status = 200;
  std::map<std::string, std::string> headers;
  std::string body;

  bool operator==(const Response &) const = default;
};

struct TransportError {
  std::string description;

  bool operator==(const TransportError &) const = default;
};

// The outcome of matching one route: pass, answer with a response, or fail
// with a transport error.
struct MatchResult {
  bool matched = false;
  std::optional<Response> response;
  std::optional<TransportError> error;

  static MatchResult pass() { return MatchResult{}; }
  static MatchResult ok(Response value) {
    MatchResult out;
    out.matched = true;
    out.response = std::move(value);
    return out;
  }
  static MatchResult fail(TransportError value) {
    MatchResult out;
    out.matched = true;
    out.error = std::move(value);
    return out;
  }
};

// A route claims a request by returning a response or error, or passes by
// returning MatchResult::pass().
struct Route {
  std::function<asio::awaitable<MatchResult>(const Request &, const Url &url)> match;
};

// Static JSON route: exact method + origin/path match answered with a fixed body.
Route json(std::string method, std::string url, Json body);

inline constexpr std::size_t LOG_LIMIT = 1000;

// Each run owns its routes and request log; unmatched destinations fail loudly
// so a simulation can never reach the real network.
class Run {
 public:
  using Clock = std::function<double()>;  // milliseconds since the epoch

  explicit Run(std::vector<Route> routes = {}, Clock clock = {});

  asio::awaitable<Result<Response, TransportError>> execute(const Request &request);
  const std::vector<LogEntry> &log() const { return log_; }

 private:
  std::vector<Route> routes_;
  Clock clock_;
  std::vector<LogEntry> log_;
};

}  // namespace lazycode::simulation::network
