#pragma once

#include <set>
#include <string>

#include "schema/model.hpp"

namespace lazycode::ai::tool_model_policy {

struct ModelTools {
  std::set<std::string> hidden;
  std::set<std::string> direct;

  bool operator==(const ModelTools &) const = default;
};

// Selects tools hidden from direct exposure and tools exposed directly, based on
// the active model and whether websearch and full Code Mode are available.
ModelTools modelTools(const schema::model::Info *model, bool websearch, bool fullCodeMode);

}  // namespace lazycode::ai::tool_model_policy
