#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "schema/config.hpp"
#include "schema/session.hpp"

namespace lazycode::schema::subagent_depth {

using SessionLookup = std::function<std::optional<session::Info>(const session::ID &)>;

// The configured limit if another generation of children would exceed it.
// `entries` stands in for Config.Interface.entries(), and `sessions` for the
// Session lookup service.
std::optional<int64_t> reached(const session::Info &parent, const SessionLookup &sessions,
                               const std::vector<config::Entry> &entries);

}  // namespace lazycode::schema::subagent_depth
