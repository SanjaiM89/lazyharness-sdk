#include "schema/session_id.hpp"

#include "schema/identifier.hpp"

namespace lazycode::schema::session_id {

bool isValid(std::string_view value) { return value.starts_with("ses"); }

std::optional<SessionID> decode(std::string_view value) {
  if (!isValid(value)) return std::nullopt;
  return std::string(value);
}

SessionID create() { return "ses_" + identifier::descending(); }

}  // namespace lazycode::schema::session_id
