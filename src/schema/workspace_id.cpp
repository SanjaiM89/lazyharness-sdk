#include "schema/workspace_id.hpp"

#include "schema/identifier.hpp"

namespace lazycode::schema::workspace_id {

bool isValid(std::string_view value) {
  if (!value.starts_with("wrk_") || value.size() == 4) return false;
  for (size_t index = 4; index < value.size(); index++) {
    const char c = value[index];
    const bool valid = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    if (!valid) return false;
  }
  return true;
}

std::optional<WorkspaceID> decode(std::string_view value) {
  if (!isValid(value)) return std::nullopt;
  return std::string(value);
}

std::string create() { return "wrk_" + identifier::ascending(); }

std::string ascending(std::optional<std::string> id) {
  if (id && !id->empty()) return *id;
  return create();
}

}  // namespace lazycode::schema::workspace_id
