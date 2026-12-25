#pragma once

#include <string>

#include "schema/model.hpp"

namespace lazycode::schema::plugin_identity {

struct Model {
  std::string name;
  model::Ref ref;
};

// Renders the structured model block inserted by the identity plugin.
std::string identity(const Model &model);

}  // namespace lazycode::schema::plugin_identity
