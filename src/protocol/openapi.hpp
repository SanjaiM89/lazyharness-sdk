#pragma once

#include "protocol/api.hpp"

namespace lazycode::protocol {

// Move a parameter's schema description onto the parameter itself, where
// OpenAPI documents it. Upstream Effect writes it into the schema:
// `.annotate` sets `schema.description`, and `.annotateKey` adds a
// `{ description }` member to `schema.allOf`. A lone allOf member is
// unwrapped. Returns the document, changed in place.
lazycode::schema::Json liftParameterDescriptions(lazycode::schema::Json document);

// Content-address anonymous components, fold identical ones, and collapse
// duplicate schema copies so unrelated additions stay local. Throws
// std::runtime_error on a recursive anonymous component or a content-address
// collision.
lazycode::schema::Json stabilizeOpenApi(lazycode::schema::Json source);

}  // namespace lazycode::protocol
