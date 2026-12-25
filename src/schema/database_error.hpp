#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lazycode::schema::database_error {

// The driver-level failure behind a SQL error: a message and/or SQLite result
// code (`errno` on Bun, `errcode` on node:sqlite).
struct DriverError {
  std::optional<std::string> message;
  std::optional<std::int64_t> resultCode;
};

// A SqlError reason, carrying the Effect SQL tag and optional driver cause.
struct SqlError {
  std::string reasonTag;
  std::optional<DriverError> cause;
};

struct Cause;
struct Error;

// One reason in a Cause: a typed failure, a defect, or an interrupt.
struct CauseReason {
  enum class Kind { fail, die, interrupt };

  Kind kind = Kind::fail;
  std::shared_ptr<Error> error;
};

struct Cause {
  std::vector<CauseReason> reasons;
};

// The portable shape of the Effect / Drizzle error values the database helpers
// inspect. Query errors may wrap a Cause or a direct error.
struct Error {
  enum class Kind { sql, query, opaque };

  Kind kind = Kind::opaque;
  SqlError sql;
  std::shared_ptr<Cause> queryCause;
  std::shared_ptr<Error> queryDirect;
  std::optional<std::string> message;
};

// Effect's Cause.squash for this model: first typed failure, else first defect.
std::shared_ptr<Error> squash(const Cause &cause);

}  // namespace lazycode::schema::database_error
