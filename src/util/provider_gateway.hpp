#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace lazycode::util::provider_gateway {

// A secret's fingerprint for a cache or change key, or an empty string without one.
std::string fingerprint(std::optional<std::string_view> secret);

}  // namespace lazycode::util::provider_gateway
