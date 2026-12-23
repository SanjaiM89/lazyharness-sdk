#pragma once

#include <string_view>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// A content-addressed blob name: the lowercase hex SHA-256.
bool isMediaHash(std::string_view value);

// media.get lives in the experimental group (see experimental.ts).
Route mediaGetEndpoint();

}  // namespace lazycode::protocol::groups
