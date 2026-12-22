#include "schema/location_event.hpp"

namespace lazycode::schema::location_event::events {

const event::Definition &Shutdown() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "location.shutdown"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Shutdown()});
  return definitions;
}

}  // namespace lazycode::schema::location_event::events
