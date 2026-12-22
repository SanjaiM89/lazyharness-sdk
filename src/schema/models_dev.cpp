#include "schema/models_dev.hpp"

namespace lazycode::schema::models_dev::events {

const event::Definition &Refreshed() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "models-dev.refreshed"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Refreshed()});
  return definitions;
}

}  // namespace lazycode::schema::models_dev::events
