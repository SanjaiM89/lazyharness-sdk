#pragma once

#include <cstdint>
#include <string>

namespace lazycode::schema::identifier {

// 26-character IDs: 12 hex characters of a time-ordered 64-bit value followed
// by 14 random alphanumeric characters.
std::string ascending();
std::string descending();
std::string create(bool descending, int64_t timestamp = -1);

}  // namespace lazycode::schema::identifier
