#pragma once

#include "schema/database_error.hpp"

namespace lazycode::schema::database_errors {

// Whether a query error failed on a unique index. Durable Object SQLite has
// no SQLite result codes, so its unique violation is only in the message.
bool isUniqueViolation(const database_error::Error &error);

}  // namespace lazycode::schema::database_errors
