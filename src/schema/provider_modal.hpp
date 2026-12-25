#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/connection.hpp"

namespace lazycode::schema::provider_modal {

inline constexpr std::string_view providerID = "modal";
inline constexpr std::string_view envAccess = "env:MODAL_PROXY_TOKEN";

// Cache key for a loaded Modal model snapshot: the active connection's key
// (or the ambient env connection), a fingerprint of the API key, and the
// base URL with trailing slashes stripped.
std::string modelsKey(const std::optional<connection::Info> &connection, std::string_view apiKey,
                      std::string_view baseURL);

}  // namespace lazycode::schema::provider_modal
