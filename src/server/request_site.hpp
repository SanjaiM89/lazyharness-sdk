#pragma once

#include <map>
#include <optional>
#include <string>

#include "schema/codec.hpp"
#include "server/cors.hpp"

namespace lazycode::server::request_site {

struct RequestSiteRequest {
  std::string url;
  std::map<std::string, std::string> headers;
};

// API routes are called by scripts and native clients, not opened as pages
// from other sites. Browsers label requests with Sec-Fetch-Site and
// Sec-Fetch-Mode; another site may navigate to the API or call it only from an
// allowed CORS origin. Clients that send no Sec-Fetch headers (CLI, TUI, SDK,
// mobile) and same-origin or typed-in requests pass.
bool rejected(const RequestSiteRequest &request, const CorsOptions &options = {});

struct MiddlewareResponse {
  int status = 403;
  schema::Json body;
};

// The HTTP middleware transform: no response means pass the request through to
// the app; otherwise return the JSON 403 rejection.
std::optional<MiddlewareResponse> middleware(const RequestSiteRequest &request,
                                             const CorsOptions &options = {});

}  // namespace lazycode::server::request_site
