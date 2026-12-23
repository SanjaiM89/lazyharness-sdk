#pragma once

#include <functional>
#include <set>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::ai::protocols::utils::gemini_json_schema {

using Json = lazycode::schema::Json;

// Keys whose value is a map of schemas, and keys whose value is data.
inline const std::set<std::string> SCHEMA_MAPS = {
    "properties", "patternProperties", "$defs", "definitions", "dependentSchemas", "dependencies"};
inline const std::set<std::string> VALUES = {"const", "default", "enum", "examples", "dependentRequired"};

// Maps every value of a record, keeping its keys.
Json mapValues(const Json &record, const std::function<Json(const Json &, const std::string &)> &map);

// Gemini's `parametersJsonSchema` accepts standard JSON Schema, but rejects a
// few shapes published tool schemas commonly contain. Rewrites only those.
Json normalize(const Json &schema);

}  // namespace lazycode::ai::protocols::utils::gemini_json_schema
