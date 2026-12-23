#pragma once

#include "schema/codec.hpp"

namespace lazycode::ai::utils::record {

// A JSON object (what the upstream `isRecord` narrows to).
inline bool isRecord(const lazycode::schema::Json &value) { return value.is_object(); }

}  // namespace lazycode::ai::utils::record
