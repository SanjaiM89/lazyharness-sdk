#include "schema/server_event.hpp"

namespace lazycode::schema::server_event::events {

const event::Definition &Connected() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "server.connected"});
  return definition;
}

const event::Definition &Disposed() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "global.disposed"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Connected(), Disposed()});
  return definitions;
}

}  // namespace lazycode::schema::server_event::events
