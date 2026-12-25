#include "schema/database_errors.hpp"

#include <memory>
#include <string_view>

namespace lazycode::schema::database_errors {

namespace {

bool contains(std::string_view text, std::string_view pattern) {
  return text.find(pattern) != std::string_view::npos;
}

}  // namespace

bool isUniqueViolation(const database_error::Error &error) {
  using Kind = database_error::Error::Kind;
  if (error.kind != Kind::query) return false;
  const std::shared_ptr<database_error::Error> sql =
      error.queryCause ? database_error::squash(*error.queryCause) : error.queryDirect;
  if (!sql || sql->kind != Kind::sql) return false;
  if (sql->sql.reasonTag == "UniqueViolation") return true;
  if (!sql->sql.cause || !sql->sql.cause->message) return false;
  const std::string &message = *sql->sql.cause->message;
  return contains(message, "SQLITE_CONSTRAINT_UNIQUE") || contains(message, "UNIQUE constraint failed");
}

}  // namespace lazycode::schema::database_errors
