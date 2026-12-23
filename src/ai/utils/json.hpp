#pragma once

#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::ai::utils::json {

using Json = lazycode::schema::Json;

// JSON.parse: throws std::runtime_error on invalid text.
Json decodeJson(std::string_view text);

// JSON.stringify without indentation.
std::string encodeJson(const Json &value);

}  // namespace lazycode::ai::utils::json
