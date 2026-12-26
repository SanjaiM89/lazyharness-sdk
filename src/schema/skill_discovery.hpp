#pragma once

#include <string_view>

namespace lazycode::schema::skill_discovery {

// A single skill path segment: non-empty, not `.` or `..`, and free of path
// separators and NUL bytes.
bool isSafeSegment(std::string_view value);

// A safe path relative to a skill's folder: no URL/scheme, no absolute or
// query/fragment syntax, and every percent-decoded segment is safe.
bool isSafeRelativePath(std::string_view value);

}  // namespace lazycode::schema::skill_discovery
