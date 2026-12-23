#include "schema/v1/filesystem.hpp"

namespace lazycode::schema::filesystem_v1::events {

const event::Definition &Edited() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "file.edited",
      .schema = {event::field<std::string>("file")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Edited()});
  return definitions;
}

}  // namespace lazycode::schema::filesystem_v1::events
