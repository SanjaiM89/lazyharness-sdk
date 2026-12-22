#include "schema/mcp_event.hpp"

namespace lazycode::schema::mcp_event::events {

using event::field;

const event::Definition &ToolsChanged() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "mcp.tools.changed",
      .schema = {field<std::string>("server")},
  });
  return definition;
}

const event::Definition &ResourcesChanged() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "mcp.resources.changed",
      .schema = {field<std::string>("server")},
  });
  return definition;
}

// Emitted whenever a server's connection status settles (connected, failed,
// needs_auth, closed) so observers can refresh status without polling.
const event::Definition &StatusChanged() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "mcp.status.changed",
      .schema = {field<std::string>("server")},
  });
  return definition;
}

// One event from an MCP Events subscription. Delivery is at least once:
// dedupe on `id` and `eventId`.
const event::Definition &ExperimentalEvent() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "experimental.mcp.event",
      .schema = {field<std::string>("id"), field<std::string>("server"), field<std::string>("name"),
                 field<std::string>("eventId"), field<std::string>("timestamp"), field<Json>("data"),
                 field<std::optional<std::string>>("cursor"), event::optionalField<bool>("truncated")},
  });
  return definition;
}

const event::Definition &ExperimentalSubscriptionChanged() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "experimental.mcp.subscription.changed",
      .schema = {field<std::string>("id")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory(
      {ToolsChanged(), ResourcesChanged(), StatusChanged(), ExperimentalEvent(), ExperimentalSubscriptionChanged()});
  return definitions;
}

}  // namespace lazycode::schema::mcp_event::events
