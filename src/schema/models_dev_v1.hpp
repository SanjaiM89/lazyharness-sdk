#pragma once

#include "schema/codec.hpp"

namespace lazycode::schema::models_dev::v1 {

// Whether any provider in a catalog declares the v1 `npm` package field.
bool isV1(const Json &catalog);

// Converts a v1 catalog to the v2 shape. Providers and models that do not
// decode are skipped; v2 entries and mixed catalogs are preserved.
Json toV2(const Json &catalog);

}  // namespace lazycode::schema::models_dev::v1
