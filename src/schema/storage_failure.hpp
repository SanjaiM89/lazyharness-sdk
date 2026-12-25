#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "schema/database_error.hpp"

namespace lazycode::schema::storage_failure {

// The readable message for a SQLite result code that means storage itself
// cannot be used, if it is one. Extended codes map by their primary low byte.
std::optional<std::string> fromResultCode(std::optional<std::int64_t> code);

// The readable message for a SqlError the driver reported as a storage
// failure.
std::optional<std::string> fromSqlError(const database_error::SqlError &error);

// The readable message for the storage failure that failed a cause, if that is
// what failed it. Interrupts and non-SQL defects are ignored.
std::optional<std::string> message(const database_error::Cause &cause);

}  // namespace lazycode::schema::storage_failure
