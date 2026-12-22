#include "schema/installation_event.hpp"

namespace lazycode::schema::installation_event::events {

using event::field;

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "installation.updated",
      .schema = {field<std::string>("version")},
  });
  return definition;
}

const event::Definition &UpdateAvailable() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "installation.update-available",
      .schema = {field<std::string>("version")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated(), UpdateAvailable()});
  return definitions;
}

}  // namespace lazycode::schema::installation_event::events
