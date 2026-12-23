#include "ai/model.hpp"

#include <variant>

namespace lazycode::ai::model {

bool isModel(const Model &value, Kind kind) {
  if (value.kind != kind) return false;
  if (kind == Kind::language) return value.language.has_value();
  if (!value.deployment) return false;
  return std::visit([kind](const auto &record) { return record.kind == kind; }, value.deployment->api);
}

}  // namespace lazycode::ai::model
