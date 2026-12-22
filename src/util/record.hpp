#pragma once

#include <nlohmann/json.hpp>

namespace lazycode::util {

// Plain-record narrowing: objects only, never arrays or null.
inline bool isRecord(const nlohmann::json &value) { return value.is_object(); }

}  // namespace lazycode::util
