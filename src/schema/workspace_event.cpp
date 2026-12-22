#include "schema/workspace_event.hpp"

namespace lazycode::schema::workspace_event {

std::string_view toString(ConnectionState value) {
  switch (value) {
    case ConnectionState::connected: return "connected";
    case ConnectionState::connecting: return "connecting";
    case ConnectionState::disconnected: return "disconnected";
    case ConnectionState::error: return "error";
  }
  return "connecting";
}

namespace events {

using event::field;

const event::Definition &Ready() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "workspace.ready",
      .schema = {field<std::string>("name")},
  });
  return definition;
}

const event::Definition &Failed() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "workspace.failed",
      .schema = {field<std::string>("message")},
  });
  return definition;
}

const event::Definition &Status() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "workspace.status",
      .schema = {field<std::string>("workspaceID"), field<std::string>("status")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Ready(), Failed(), Status()});
  return definitions;
}

}  // namespace events

}  // namespace lazycode::schema::workspace_event

namespace lazycode::schema {
namespace wse = workspace_event;

wse::ConnectionStatus Codec<wse::ConnectionStatus>::decode(const Json &value) {
  ObjectDecoder fields(value);
  wse::ConnectionStatus out;
  out.workspaceID = fields.required<std::string>("workspaceID");
  if (!workspace_id::isValid(out.workspaceID)) fields.fail("workspaceID", "expected a wrk workspace id");
  const std::string status = fields.required<std::string>("status");
  if (status == "connected") {
    out.status = wse::ConnectionState::connected;
  } else if (status == "connecting") {
    out.status = wse::ConnectionState::connecting;
  } else if (status == "disconnected") {
    out.status = wse::ConnectionState::disconnected;
  } else if (status == "error") {
    out.status = wse::ConnectionState::error;
  } else {
    fields.fail("status", "unknown connection status");
  }
  return out;
}

Json Codec<wse::ConnectionStatus>::encode(const wse::ConnectionStatus &value) {
  return Json{{"workspaceID", value.workspaceID}, {"status", wse::toString(value.status)}};
}

}  // namespace lazycode::schema
