#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace lazycode::schema::schema {

// Branded upstream strings; validation lives in codecs and functions.
using RelativePath = std::string;
using AbsolutePath = std::string;

// Epoch milliseconds. Upstream decodes a finite number into DateTimeUtc and
// encodes it back; the wire value is the number.
using DateTimeUtcFromMillis = double;

// Upstream `PositiveInt` / `NonNegativeInt` are refined integers; C++ callers
// validate with these helpers at decode boundaries.
using PositiveInt = int64_t;
using NonNegativeInt = int64_t;

bool isPositiveInt(int64_t value);
bool isNonNegativeInt(int64_t value);

// `optional` in Effect is optionalKey plus a decode that never sees
// undefined: a missing key is absent, a present null is decoded by the inner
// schema. ObjectDecoder::optional implements the same policy.

// `statics`/`withStatics` attach methods to schema values. In C++ the methods
// live on the structs themselves, so there is nothing to attach at runtime.

}  // namespace lazycode::schema::schema
