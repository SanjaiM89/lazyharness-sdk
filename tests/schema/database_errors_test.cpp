#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "schema/database_errors.hpp"
#include "schema/storage_failure.hpp"

using namespace lazycode::schema;
namespace db = lazycode::schema::database_error;

namespace {

std::shared_ptr<db::Error> sqlError(std::string tag, std::optional<std::int64_t> code = std::nullopt,
                                    std::optional<std::string> message = std::nullopt) {
  auto error = std::make_shared<db::Error>();
  error->kind = db::Error::Kind::sql;
  error->sql.reasonTag = std::move(tag);
  if (code || message) {
    error->sql.cause = db::DriverError{std::move(message), code};
  }
  return error;
}

std::shared_ptr<db::Error> opaqueError(std::string message) {
  auto error = std::make_shared<db::Error>();
  error->kind = db::Error::Kind::opaque;
  error->message = std::move(message);
  return error;
}

std::shared_ptr<db::Cause> cause(std::vector<db::CauseReason> reasons) {
  auto out = std::make_shared<db::Cause>();
  out->reasons = std::move(reasons);
  return out;
}

db::CauseReason fail(std::shared_ptr<db::Error> error) {
  return db::CauseReason{db::CauseReason::Kind::fail, std::move(error)};
}

db::CauseReason die(std::shared_ptr<db::Error> error) {
  return db::CauseReason{db::CauseReason::Kind::die, std::move(error)};
}

db::CauseReason interrupt() { return db::CauseReason{db::CauseReason::Kind::interrupt, nullptr}; }

std::shared_ptr<db::Error> queryError(std::shared_ptr<db::Cause> nested) {
  auto error = std::make_shared<db::Error>();
  error->kind = db::Error::Kind::query;
  error->queryCause = std::move(nested);
  return error;
}

std::shared_ptr<db::Error> queryDirect(std::shared_ptr<db::Error> direct) {
  auto error = std::make_shared<db::Error>();
  error->kind = db::Error::Kind::query;
  error->queryDirect = std::move(direct);
  return error;
}

}  // namespace

TEST_CASE("DatabaseErrors identifies unique violations by tag or driver message", "[database-errors]") {
  CHECK(database_errors::isUniqueViolation(*queryError(cause({fail(sqlError("UniqueViolation"))}))));
  CHECK(database_errors::isUniqueViolation(*queryError(cause({die(sqlError("UniqueViolation"))}))));
  CHECK(database_errors::isUniqueViolation(*queryDirect(sqlError("UniqueViolation"))));

  CHECK(database_errors::isUniqueViolation(
      *queryError(cause({fail(sqlError("ConstraintFailed", 2067, "SQLITE_CONSTRAINT_UNIQUE: users.email"))}))));
  CHECK(database_errors::isUniqueViolation(
      *queryError(cause({fail(sqlError("Other", 19, "UNIQUE constraint failed: probe.value"))}))));

  CHECK_FALSE(database_errors::isUniqueViolation(
      *queryError(cause({fail(sqlError("ConstraintFailed", 19, "SQLITE_CONSTRAINT_PRIMARYKEY"))}))));
  CHECK_FALSE(database_errors::isUniqueViolation(*queryError(cause({fail(sqlError("Other"))}))));
  CHECK_FALSE(database_errors::isUniqueViolation(*queryError(cause({fail(opaqueError("UNIQUE constraint failed"))}))));
  CHECK_FALSE(database_errors::isUniqueViolation(*queryError(cause({interrupt()}))));
  CHECK_FALSE(database_errors::isUniqueViolation(*queryError(cause({}))));
  CHECK_FALSE(database_errors::isUniqueViolation(*std::make_shared<db::Error>()));

  // Cause.squash takes the first failure before any defect.
  CHECK_FALSE(database_errors::isUniqueViolation(
      *queryError(cause({fail(opaqueError("first failure")), die(sqlError("UniqueViolation"))}))));
  CHECK(database_errors::isUniqueViolation(
      *queryError(cause({interrupt(), die(sqlError("UniqueViolation")), fail(sqlError("UniqueViolation"))}))));
  CHECK(database_errors::isUniqueViolation(*queryError(cause({interrupt(), die(sqlError("UniqueViolation"))}))));
}

TEST_CASE("StorageFailure maps SQLite primary result codes to storage messages", "[database-errors]") {
  using storage_failure::fromResultCode;
  CHECK(fromResultCode(5) == std::optional<std::string>{"Storage is in use by another process"});
  CHECK(fromResultCode(6) == std::optional<std::string>{"Storage is in use by another process"});
  CHECK(fromResultCode(8) == std::optional<std::string>{"Storage is read-only"});
  CHECK(fromResultCode(10) == std::optional<std::string>{"Storage couldn't be read or written"});
  CHECK(fromResultCode(11) == std::optional<std::string>{"Storage is damaged"});
  CHECK(fromResultCode(13) == std::optional<std::string>{"Storage is full"});
  CHECK(fromResultCode(14) == std::optional<std::string>{"Storage couldn't be opened"});
  CHECK(fromResultCode(26) == std::optional<std::string>{"Storage is damaged"});

  CHECK(fromResultCode(517) == std::optional<std::string>{"Storage is in use by another process"});
  CHECK(fromResultCode(266) == std::optional<std::string>{"Storage couldn't be read or written"});
  CHECK(fromResultCode(269) == std::optional<std::string>{"Storage is full"});
  CHECK_FALSE(fromResultCode(std::nullopt));
  CHECK_FALSE(fromResultCode(0));
  CHECK_FALSE(fromResultCode(1));
  CHECK_FALSE(fromResultCode(19));
  CHECK_FALSE(fromResultCode(20));
  CHECK_FALSE(fromResultCode(100));

  CHECK(storage_failure::fromSqlError(db::SqlError{"Busy", db::DriverError{std::nullopt, 5}}) ==
        std::optional<std::string>{"Storage is in use by another process"});
  CHECK_FALSE(storage_failure::fromSqlError(db::SqlError{"UniqueViolation", db::DriverError{"failed", 19}}));
  CHECK_FALSE(storage_failure::fromSqlError(db::SqlError{"Busy", std::nullopt}));
}

TEST_CASE("StorageFailure.message finds storage errors through direct, defect and nested query causes", "[database-errors]") {
  using storage_failure::message;
  CHECK(message(db::Cause{{fail(sqlError("Busy", 13))}}) == std::optional<std::string>{"Storage is full"});
  CHECK(message(db::Cause{{die(sqlError("Busy", 517))}}) ==
        std::optional<std::string>{"Storage is in use by another process"});

  // The first SQL error is a constraint, so the mapped one later in the cause wins.
  CHECK(message(db::Cause{{
            fail(sqlError("ConstraintFailed", 19, "UNIQUE constraint failed")),
            fail(sqlError("Busy", 8)),
            fail(sqlError("Busy", 13)),
        }}) == std::optional<std::string>{"Storage is read-only"});

  CHECK(message(db::Cause{{fail(queryError(cause({fail(sqlError("Busy", 266))})))}}) ==
        std::optional<std::string>{"Storage couldn't be read or written"});
  CHECK(message(db::Cause{{die(queryError(cause({fail(queryError(cause({fail(sqlError("Busy", 26))})))})))}}) ==
        std::optional<std::string>{"Storage is damaged"});

  CHECK_FALSE(message(db::Cause{}));
  CHECK_FALSE(message(db::Cause{{interrupt()}}));
  CHECK_FALSE(message(db::Cause{{die(opaqueError("database or disk is full"))}}));
  CHECK_FALSE(message(db::Cause{{fail(sqlError("ConstraintFailed", 19, "UNIQUE constraint failed"))}}));
  CHECK_FALSE(message(db::Cause{{fail(queryError(cause({fail(opaqueError("missing table"))})))}}));
  CHECK_FALSE(message(db::Cause{{fail(queryDirect(sqlError("Busy", 13)))} }));
}
