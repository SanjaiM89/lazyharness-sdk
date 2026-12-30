#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <variant>

#include "protocol/errors.hpp"
#include "schema/codec.hpp"
#include "schema/location.hpp"
#include "schema/session.hpp"

namespace lazycode::server::location {

// The location middleware's Effect service wiring lives with the HTTP layer.
// These helpers port its synchronous pieces: error mapping, response envelope,
// session lookup and request directory resolution.

// FileSystem.DirectoryNotFoundError input.
struct DirectoryNotFound {
  std::string directory;
};

// locationErrors: a missing directory becomes LocationNotFoundError.
protocol::LocationNotFoundError locationError(const DirectoryNotFound &error);

// response: wraps data with the resolved location info.
template <class T>
struct Response {
  schema::location::Info location;
  T data;

  bool operator==(const Response &) const = default;
};

template <class T>
Response<T> response(const schema::location::Info &location, T data) {
  return Response<T>{location, std::move(data)};
}

// Session.Interface.get: an absent value is Session.NotFoundError.
using SessionLookup = std::function<std::optional<schema::session::Info>(const std::string &)>;

using SessionInfoOutcome =
    std::variant<schema::session::Info, protocol::InvalidRequestError, protocol::SessionNotFoundError>;

// Decodes the raw session ID and reads the session, translating invalid IDs
// and missing sessions into their protocol errors.
SessionInfoOutcome sessionInfo(const SessionLookup &sessions, const schema::Json &sessionID);

// The location-relevant request surface: URL and lowercase headers.
struct Request {
  std::string url;
  std::map<std::string, std::string> headers;
};

// process.cwd() fallback used when no directory is supplied.
std::string currentDirectory();

// requestRef: the location[directory] query parameter wins, then a non-empty
// x-opencode-directory header percent-decoded with a raw fallback, then the
// fallback directory.
schema::location::Ref requestRef(const Request &request, const std::string &fallback);
schema::location::Ref requestRef(const Request &request);

}  // namespace lazycode::server::location
