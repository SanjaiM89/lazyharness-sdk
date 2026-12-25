#include "util/session_environment.hpp"

namespace lazycode::util::session_environment {

std::optional<Variables> Store::get(const std::string &sessionID) const {
  const auto found = environments_.find(sessionID);
  if (found == environments_.end()) return std::nullopt;
  return found->second;
}

void Store::set(const std::string &sessionID, Variables variables) {
  environments_.insert_or_assign(sessionID, std::move(variables));
}

void Store::clear(const std::string &sessionID) { environments_.erase(sessionID); }

}  // namespace lazycode::util::session_environment
