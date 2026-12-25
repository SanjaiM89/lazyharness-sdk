#include "schema/storage_failure.hpp"

#include <cstdint>
#include <vector>

namespace lazycode::schema::storage_failure {

namespace {

void collectSqlErrors(const database_error::Cause &cause,
                      std::vector<database_error::SqlError> &out) {
  using Error = database_error::Error;
  for (const auto &reason : cause.reasons) {
    if (reason.kind == database_error::CauseReason::Kind::interrupt || !reason.error) continue;
    if (reason.error->kind == Error::Kind::sql) {
      out.push_back(reason.error->sql);
    } else if (reason.error->kind == Error::Kind::query && reason.error->queryCause) {
      collectSqlErrors(*reason.error->queryCause, out);
    }
  }
}

}  // namespace

std::optional<std::string> fromResultCode(std::optional<std::int64_t> code) {
  if (!code) return std::nullopt;
  switch (static_cast<std::uint64_t>(*code) & 0xff) {
    case 5:
    case 6:
      return "Storage is in use by another process";
    case 8:
      return "Storage is read-only";
    case 10:
      return "Storage couldn't be read or written";
    case 11:
    case 26:
      return "Storage is damaged";
    case 13:
      return "Storage is full";
    case 14:
      return "Storage couldn't be opened";
    default:
      return std::nullopt;
  }
}

std::optional<std::string> fromSqlError(const database_error::SqlError &error) {
  if (!error.cause) return std::nullopt;
  return fromResultCode(error.cause->resultCode);
}

std::optional<std::string> message(const database_error::Cause &cause) {
  std::vector<database_error::SqlError> errors;
  collectSqlErrors(cause, errors);
  for (const auto &error : errors) {
    if (const auto found = fromSqlError(error)) return found;
  }
  return std::nullopt;
}

}  // namespace lazycode::schema::storage_failure
