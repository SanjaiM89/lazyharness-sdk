#pragma once

#include "protocol/api.hpp"
#include "schema/session.hpp"

namespace lazycode::protocol::groups {

// Kept so existing imports of SessionsCursor from Protocol keep working.
using SessionsCursor = lazycode::schema::session::ListCursor;

// server.session: the session lifecycle routes. Inline request/response
// schemas are identified as "object" until the server port gives them typed
// codecs.
Group makeSessionGroup();

}  // namespace lazycode::protocol::groups
