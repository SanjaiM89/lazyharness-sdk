#pragma once

#include "ai/route/executor.hpp"
#include "ai/route/executor_service.hpp"
#include "platform/http_client.hpp"

namespace lazycode::ai::route::executor {

// The executor over a real HTTP client: one streaming send per call with the
// middleware applied around it, the execute options' client certificate and
// per-phase timeouts, and the response classified by status. Body read
// failures become Network or Timeout reasons, keeping the response context.
Execute httpExecute(platform::HttpClient client);

}  // namespace lazycode::ai::route::executor
