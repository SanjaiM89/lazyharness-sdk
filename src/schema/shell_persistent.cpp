#include "schema/shell_persistent.hpp"

namespace lazycode::schema::shell_persistent {

bool isMarked(const nlohmann::json &value) {
  if (!value.is_object()) return false;
  const auto found = value.find(std::string(field));
  return found != value.end() && found->is_boolean() && found->get<bool>();
}

Marker present(const Marker &value) { return value.persistent.has_value() ? value : Marker{}; }

}  // namespace lazycode::schema::shell_persistent
