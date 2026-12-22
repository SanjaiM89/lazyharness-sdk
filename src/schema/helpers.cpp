#include "schema/helpers.hpp"

namespace lazycode::schema::schema {

bool isPositiveInt(int64_t value) { return value > 0; }

bool isNonNegativeInt(int64_t value) { return value >= 0; }

}  // namespace lazycode::schema::schema
