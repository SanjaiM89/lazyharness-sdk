#pragma once

#include <string_view>
#include <vector>

#include "protocol/groups/machine.hpp"
#include "util/tracing.hpp"

namespace lazycode::server::request_tracing {

// The token a browser link cannot put in an Authorization header carries.
inline constexpr std::string_view AUTH_TOKEN_QUERY = "auth_token";

// Re-exported from util/tracing for request code, matching the upstream
// `export { withoutParentSpan } from "@opencode/util/observability/tracing"`.
using util::tracing::withoutParentSpan;

// Query parameters redacted wherever logs or traces a request URL: Effect's
// default redacted URL names, plus the credentials this server takes in a URL
// (Basic credentials through the link token, and connect/file tickets).
const std::vector<std::string_view> &redactedUrlParams();

}  // namespace lazycode::server::request_tracing
