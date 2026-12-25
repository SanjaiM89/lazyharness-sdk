#pragma once

#include <optional>
#include <string>

#include "schema/agent.hpp"
#include "schema/instructions.hpp"

namespace lazycode::schema::agent_instructions {

// The value stored for the `core/agent` source: both texts are kept with the
// value so the unselected text can still be sent after an edit or removal.
struct Selected {
  std::string id;
  std::string active;
  std::string inactive;
  std::string changed;

  bool operator==(const Selected &) const = default;
};

std::optional<Selected> selected(const ::lazycode::schema::agent::Info &agent);

// Closes one agent's instructions into the `core/agent` instruction source.
::lazycode::util::instructions::List make(const ::lazycode::schema::agent::Info &agent);

}  // namespace lazycode::schema::agent_instructions

namespace lazycode::schema {

template <>
struct Codec<agent_instructions::Selected> {
  static agent_instructions::Selected decode(const Json &value);
  static Json encode(const agent_instructions::Selected &value);
};

}  // namespace lazycode::schema
