#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "schema/instructions.hpp"

namespace lazycode::schema::machine_instructions {

enum class Availability { usable, needsYou };
std::string_view toString(Availability value);

struct Entry {
  std::string name;
  Availability availability = Availability::usable;

  bool operator==(const Entry &) const = default;
};

// Renders the machines a tool path can name. Only machines that need someone
// to act are listed apart; usable machines carry the path-naming guidance.
std::string render(const std::vector<Entry> &entries);

// The delta between two machine lists. A session that has had no usable machine
// restates the whole list when the first usable machine appears.
std::string update(const std::vector<Entry> &previous, const std::vector<Entry> &current);

// Builds the `core/machines/v2` instruction source for the available entries.
::lazycode::util::instructions::List load(const std::vector<Entry> &entries);

}  // namespace lazycode::schema::machine_instructions

namespace lazycode::schema {

template <>
struct Codec<machine_instructions::Entry> {
  static machine_instructions::Entry decode(const Json &value);
  static Json encode(const machine_instructions::Entry &value);
};

}  // namespace lazycode::schema
