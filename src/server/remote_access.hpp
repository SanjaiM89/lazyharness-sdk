#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/config.hpp"
#include "schema/managed_policy.hpp"

namespace lazycode::server::remote_access {

// Requests without a socket (embedded routes, workerd) and Unix socket
// requests have no peer address; loopback addresses are local to the server.
bool remotePeer(const std::optional<std::string> &address);

// The denial message for the `experimental.server.pair` statement, or no
// message when remote access is not denied.
std::optional<std::string> deniedMessage(const std::vector<schema::config::Entry> &entries);
std::optional<std::string> deniedMessage(const std::vector<schema::managed_policy::Document> &entries);

}  // namespace lazycode::server::remote_access
