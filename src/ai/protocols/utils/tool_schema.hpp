#pragma once

#include <vector>

#include "ai/model.hpp"
#include "ai/schema/messages.hpp"
#include "ai/schema/tools.hpp"
#include "schema/codec.hpp"

// Tool schema handling shared by every protocol, applied once to a request
// before a body is built: the root is always an object, then an explicit
// sanitizer wins, the protocol's default, then the model-name family.
namespace lazycode::ai::protocols::utils::tool_schema_projection {

using Json = lazycode::schema::Json;

// Gemini's normalization (utils/gemini-json-schema.ts).
Json gemini(const Json &schema);

// Moonshot's normalization: no `$ref` siblings, tuple arrays as a schema
// object, and a `type` on untyped enums.
Json moonshot(const Json &schema);

// `entries` with every tool input schema projected for `model`.
std::vector<schema::ToolEntry> tools(const std::vector<schema::ToolEntry> &entries, const model::Model &model);

}  // namespace lazycode::ai::protocols::utils::tool_schema_projection
