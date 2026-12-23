#pragma once

#include <map>
#include <optional>
#include <string>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// `location[directory]`: the location a request runs in. Sent as a deep
// object; omitting it uses the server's default location.
struct LocationQuery {
  struct Location {
    std::optional<std::string> directory;

    bool operator==(const Location &) const = default;
  };

  std::optional<Location> location;

  bool operator==(const LocationQuery &) const = default;
};

// Parse the deep-object query form (`location[directory]=/x`).
LocationQuery locationQueryFrom(const std::map<std::string, std::string> &query);

// The `location` query parameter every location-scoped route declares.
QueryParameter locationQueryParameter();

// The scratch location endpoint; the experimental group registers it.
Route scratchEndpoint();

// server.location: the routes every location-scoped client starts with.
Group makeLocationGroup();

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::groups::LocationQuery::Location> {
  static lazycode::protocol::groups::LocationQuery::Location decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::LocationQuery::Location &value);
};

template <>
struct Codec<lazycode::protocol::groups::LocationQuery> {
  static lazycode::protocol::groups::LocationQuery decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::LocationQuery &value);
};

}  // namespace lazycode::schema
