#include "schema/v1/legacy_event.hpp"

namespace lazycode::schema::legacy_event_v1 {

const event::Definition &CommandExecuted() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "command.executed",
      .schema = {event::field<std::string>("name"), event::field<std::string>("sessionID"),
                 event::field<std::string>("arguments"), event::field<std::string>("messageID")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({CommandExecuted()});
  return definitions;
}

}  // namespace lazycode::schema::legacy_event_v1
