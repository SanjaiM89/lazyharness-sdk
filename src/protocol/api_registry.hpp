#pragma once

#include "protocol/api.hpp"

namespace lazycode::protocol {

// The whole HTTP API, with the given event group (makeApi upstream).
Api makeApi(Group eventGroup);

// The API with the default event stream definitions (makeDefaultApi).
Api makeDefaultApi();

}  // namespace lazycode::protocol
