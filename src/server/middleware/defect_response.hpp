#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "protocol/errors.hpp"
#include "schema/database_error.hpp"
#include "util/logging.hpp"

namespace lazycode::server::middleware::defect_response {

inline constexpr const char *DEFAULT_MESSAGE =
    "Server failed to handle the request. Check server logs for details.";
inline constexpr std::string_view REDACTED = "REDACTED";

// Effect's UrlParams.redactUrl: userinfo becomes REDACTED:REDACTED, query
// values become REDACTED when their decoded names match, and all other text
// is preserved. Names default to the server's redacted URL params.
std::string redactUrl(std::string_view url, const std::vector<std::string_view> &names);

std::string redactUrl(std::string_view url);

struct Input {
  int status = 500;
  // Effect's HttpServerResponse body tag; only "Empty" is replaced.
  std::string bodyTag;
  std::string method;
  std::string url;
  schema::database_error::Cause cause;
};

struct Applied {
  protocol::UnknownError error;
  util::logging::Record log;
  int status = 500;
};

// Returns the `err_`-prefixed reference; empty uses crypto.randomUUID().
using RefFactory = std::function<std::string()>;

// Replaces exactly Effect's empty 500 response. Declared errors, route not
// found, defects carrying their own response and aborts keep their response.
std::optional<Applied> apply(const Input &input, RefFactory makeRef = {});

}  // namespace lazycode::server::middleware::defect_response
