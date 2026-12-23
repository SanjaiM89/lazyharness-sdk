#pragma once

#include <string>

#include "schema/codec.hpp"

namespace lazycode::ai::utils {

// Replace lone UTF-16 surrogates with U+FFFD in a string. Upstream takes a
// generic JS value and preserves object identity for unchanged subtrees; here
// the wire form is JSON, so the tree overload covers request bodies and the
// Asset/Secret leaves are handled by their own codecs.
std::string sanitizeSurrogates(std::string value);

// Every string and object key of a JSON value, recursively. A value with no
// lone surrogates comes back unchanged.
lazycode::schema::Json sanitizeSurrogates(const lazycode::schema::Json &value);

}  // namespace lazycode::ai::utils
