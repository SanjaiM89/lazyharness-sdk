#pragma once

#include <map>
#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::session_metadata {

// Host-supplied session annotations, durable and opaque to core.
using SessionMetadata = std::map<std::string, Json>;

}  // namespace lazycode::schema::session_metadata
