#include "schema/lsp_event.hpp"

namespace lazycode::schema::lsp_event::events {

const event::Definition &Updated() {
  static const event::Definition definition = event::ephemeral(event::Input{.type = "lsp.updated"});
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Updated()});
  return definitions;
}

}  // namespace lazycode::schema::lsp_event::events
