#pragma once

#include <string>

namespace lazycode::schema::snapshot {

// A snapshot identifier; the storage layer owns the on-disk shape.
using ID = std::string;

}  // namespace lazycode::schema::snapshot
