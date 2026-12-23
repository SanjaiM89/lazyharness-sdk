#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "protocol/api.hpp"

namespace lazycode::protocol::client {

// The client's middleware identities. The C++ port has no Effect services,
// so each is a plain type carrying the errors it can report.
struct LocationMiddleware {
  static constexpr std::string_view service = "@opencode/client/LocationMiddleware";
};
struct SessionLocationMiddleware {
  static constexpr std::string_view service = "@opencode/client/SessionLocationMiddleware";
};

// The API as the generated client sees it.
Api clientApi();

// Group name -> client namespace.
const std::map<std::string, std::string> &groupNames();

// Experimental routes nest under client.experimental: the URL decides, not
// the OpenAPI id.
std::optional<std::string> clientNamespace(const Route &endpoint);

// The client paths that shipped before experimental methods moved under
// client.experimental. Each keeps a deprecated alias until the next minor.
const std::set<std::string> &deprecatedClientPaths();

// Endpoints the Promise and Effect clients leave out.
const std::set<std::string> &promiseOmitEndpoints();
const std::set<std::string> &effectOmitEndpoints();

}  // namespace lazycode::protocol::client
