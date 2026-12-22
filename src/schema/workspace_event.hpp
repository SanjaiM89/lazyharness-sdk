#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"
#include "schema/workspace_id.hpp"

namespace lazycode::schema::workspace_event {

enum class ConnectionState { connected, connecting, disconnected, error };
std::string_view toString(ConnectionState value);

struct ConnectionStatus {
  workspace_id::WorkspaceID workspaceID;
  ConnectionState status = ConnectionState::connecting;

  bool operator==(const ConnectionStatus &) const = default;
};

namespace events {

const event::Definition &Ready();
const event::Definition &Failed();
const event::Definition &Status();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::workspace_event

namespace lazycode::schema {

template <>
struct Codec<workspace_event::ConnectionStatus> {
  static workspace_event::ConnectionStatus decode(const Json &value);
  static Json encode(const workspace_event::ConnectionStatus &value);
};

}  // namespace lazycode::schema
