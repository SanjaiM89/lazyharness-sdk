#pragma once

#include <string>

#include "schema/codec.hpp"

namespace lazycode::util {

// Deterministic JSON: object keys sorted and no insignificant whitespace.
// Numbers follow the JSON writer (integral doubles may print with `.0`, unlike
// JavaScript's JSON.stringify; see DIVERGENCES.md).
std::string canonicalJson(const lazycode::schema::Json &value);

}  // namespace lazycode::util
