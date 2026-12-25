#include "schema/database_error.hpp"

namespace lazycode::schema::database_error {

std::shared_ptr<Error> squash(const Cause &cause) {
  using Kind = CauseReason::Kind;
  for (const auto &reason : cause.reasons) {
    if (reason.kind == Kind::fail && reason.error) return reason.error;
  }
  for (const auto &reason : cause.reasons) {
    if (reason.kind == Kind::die && reason.error) return reason.error;
  }
  return nullptr;
}

}  // namespace lazycode::schema::database_error
