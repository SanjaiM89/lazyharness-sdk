#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace lazycode::schema::database_migrations {

// One declarative migration descriptor: SQL statements run in order, with
// foreign-key checks disabled when foreignKeys is false.
struct Migration {
  std::string id;
  bool foreignKeys = true;
  std::vector<std::string> statements;

  bool operator==(const Migration &) const = default;
};

// The 72 declarative SQL migrations in their generated application order.
// Imperative migrations stay with the database runtime.
const std::vector<Migration> &all();

const Migration *find(std::string_view id);

std::vector<std::string> ids();

}  // namespace lazycode::schema::database_migrations
