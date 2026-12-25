#pragma once

#include <optional>
#include <string>

#include "client/service.hpp"

namespace lazycode::client::service {

bool matchesVersion(const std::optional<std::string> &version, const DiscoverOptions &options);

}  // namespace lazycode::client::service
