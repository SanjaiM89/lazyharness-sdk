#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "schema/instructions.hpp"
#include "schema/reference.hpp"

namespace lazycode::schema::reference_instructions {

struct Summary {
  std::string name;
  std::string path;
  std::optional<std::string> description;

  bool operator==(const Summary &) const = default;
};

std::vector<std::string> entries(const std::vector<Summary> &references);
std::string render(const std::vector<Summary> &references);
std::string update(const std::vector<Summary> &previous, const std::vector<Summary> &current);

// Builds the `core/reference-guidance` source from the available reference
// list, matching ReferenceInstructions.load.
::lazycode::util::instructions::List load(const std::vector<::lazycode::schema::reference::Info> &references);

// Injected equivalent of the ReferenceInstructions service: `list` supplies the
// current references and `load` builds guidance from them.
struct Service {
  std::function<std::vector<::lazycode::schema::reference::Info>()> list;

  ::lazycode::util::instructions::List load() const;
};

}  // namespace lazycode::schema::reference_instructions

namespace lazycode::schema {

template <>
struct Codec<reference_instructions::Summary> {
  static reference_instructions::Summary decode(const Json &value);
  static Json encode(const reference_instructions::Summary &value);
};

}  // namespace lazycode::schema
