#include "schema/worktree_event.hpp"

namespace lazycode::schema::worktree_event::events {

using event::field;

const event::Definition &Ready() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "worktree.ready",
      .schema = {field<std::string>("name"), event::optionalField<std::string>("branch")},
  });
  return definition;
}

const event::Definition &Failed() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "worktree.failed",
      .schema = {field<std::string>("message")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({Ready(), Failed()});
  return definitions;
}

}  // namespace lazycode::schema::worktree_event::events
