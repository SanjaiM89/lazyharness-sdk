#pragma once

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// server.voice: experimental server-brokered voice session routes.
Group makeVoiceGroup();

}  // namespace lazycode::protocol::groups
