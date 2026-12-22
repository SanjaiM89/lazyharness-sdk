#include "schema/vcs_event.hpp"

namespace lazycode::schema::vcs_event::events {

const event::Definition &BranchUpdated() {
  static const event::Definition definition = event::ephemeral(event::Input{
      .type = "vcs.branch.updated",
      .schema = {event::optionalField<std::string>("branch")},
  });
  return definition;
}

const std::vector<event::Definition> &Definitions() {
  static const std::vector<event::Definition> definitions = event::inventory({BranchUpdated()});
  return definitions;
}

}  // namespace lazycode::schema::vcs_event::events
