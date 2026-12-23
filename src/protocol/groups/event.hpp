#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "protocol/api.hpp"
#include "schema/event.hpp"

namespace lazycode::protocol::groups {

// The first event of every stream. Its `stream` id addresses the stream, e.g.
// in experimental.space.subscribe.
inline constexpr std::string_view SERVER_CONNECTED = "server.connected";

// Every member of the public event union, in union order: the server
// definitions, the space events the feed sends to subscribed streams, rpc
// events (matched by their type prefix) and server.connected.
std::vector<lazycode::schema::event::Definition> eventDefinitions();

// Whether a type is a public event: a server definition, rpc.<...> or
// server.connected. Space feed events are not included, matching upstream.
bool isOpenCodeEvent(std::string_view type);

// Decode one V2Event payload, dispatching on its type.
lazycode::Result<lazycode::schema::Json, lazycode::schema::DecodeError> decodeOpenCodeEvent(
    const lazycode::schema::Json &value);

// Encode a decoded V2Event payload back to the wire.
lazycode::schema::Json encodeOpenCodeEvent(const lazycode::schema::Json &value);

// Query: only send these types, plus the initial server.connected event.
struct EventSubscribeQuery {
  std::optional<std::vector<std::string>> types;

  bool operator==(const EventSubscribeQuery &) const = default;
};

// server.event: the event stream route.
Group makeEventGroup();

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::groups::EventSubscribeQuery> {
  static lazycode::protocol::groups::EventSubscribeQuery decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::EventSubscribeQuery &value);
};

}  // namespace lazycode::schema
